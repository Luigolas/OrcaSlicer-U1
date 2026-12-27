#pragma once

#include <chrono>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <wx/string.h>
#include <wx/timer.h>

#include "PageServer.hpp"

class wxWebView;

namespace Slic3r {

class SnapmakerHost;

namespace GUI {

class SMUserLogin;
class SSWCP_Instance;
class WebDeviceDialog;
class WebPreprintDialog;

// The Snapmaker Orca release the web interface and the code in this folder come from. The interface asks for it.
inline constexpr const char* SNAPMAKER_ORCA_VERSION = "2.4.0";

// A printer the user connected to once, as Snapmaker's pages list it.
struct DeviceInfo
{
    std::string              ip;
    std::string              dev_id;
    std::string              dev_name;
    std::string              model_name;
    std::string              preset_name;
    bool                     connected{false};
    std::string              img;
    std::vector<std::string> nozzle_sizes;
    std::vector<std::string> nozzle_volume_type;
    std::string              sn;
    int                      protocol{0};
    std::string              api_key;
    std::string              user;
    std::string              password;
    std::string              ca;
    std::string              cert;
    std::string              key;
    std::string              clientId;
    int                      port{0};
    std::string              link_mode;
    std::string              userid;
    std::string              id;
};
void to_json(nlohmann::json& j, const DeviceInfo& info);
// A key that is missing or of another type keeps its default.
void from_json(const nlohmann::json& j, DeviceInfo& info);

// The account signed in at id.snapmaker.com. Kept in memory only: Snapmaker's page keeps its own cookie, so the next
// start signs in from that.
class SnapmakerUser
{
public:
    bool is_user_login() const { return m_login; }
    void set_user_login(bool login);

    const std::string& get_user_name() const { return m_name; }
    const std::string& get_user_token() const { return m_token; }
    const std::string& get_user_icon_url() const { return m_icon_url; }
    const std::string& get_user_id() const { return m_id; }
    const std::string& get_user_account() const { return m_account; }
    void               set_user_name(const std::string& v) { m_name = v; }
    void               set_user_token(const std::string& v) { m_token = v; }
    void               set_user_icon_url(const std::string& v) { m_icon_url = v; }
    void               set_user_id(const std::string& v) { m_id = v; }
    void               set_user_account(const std::string& v) { m_account = v; }
    void               clear();

    // What Snapmaker's pages are told about the account.
    nlohmann::json state() const;

private:
    std::string m_name, m_token, m_icon_url, m_id, m_account;
    bool        m_login{false};
};

// Text from Snapmaker's pages and servers without the account's token, name, mail and phone number, the printers'
// keys, and the queries of web addresses, for the log file, which users attach to bug reports.
std::string without_account_details(const std::string& text);

// Everything Snapmaker's pages need from the application: the local server they are loaded from, the account, the
// connected printer and the pages waiting for a change. One object, so OrcaSlicer's own classes only need to create
// it, stop it, and ask it for a page. All members are for the main thread, except the printer ones.
class SnapmakerApp
{
public:
    // The fork is updated from its own releases, never by OrcaSlicer's updater.
    static constexpr bool        REPLACES_ORCA_UPDATES = true;
    static constexpr const char* RELEASES_URL          = "https://github.com/Luigolas/OrcaSlicer-U1/releases";

    static SnapmakerApp& get();

    // Pages of the bundled web interface.
    enum class Page { Home = 0, Preprint = 1, Device = 2, Offline = 3 };

    void start();
    void stop();

    // "http://localhost:<port>/web/flutter_web/index.html?path=<page>", with the locale Snapmaker's pages expect.
    wxString    page_url(Page page);
    // Adds the locale and host parameters Snapmaker's pages read from their address.
    static wxString localized_url(const wxString& url);
    std::string base_url();
    static bool is_page_url(const wxString& url);
    // True for the printers whose device page is Snapmaker's.
    static bool handles_printer(const std::string& printer_model);

    // Account
    SnapmakerUser* user() { return &m_user; }
    void           request_login();
    void           request_logout();
    void           on_token_captured(std::size_t generation);
    bool           is_token_refresh_current(std::size_t generation) const { return generation == m_refresh_generation; }
    std::size_t    token_refresh_generation() const { return m_refresh_generation; }
    static bool    china_region();
    // The account row of the home page: true if the command was one of its.
    bool           handle_home_command(const std::string& command);

    // Printer. Safe from any thread.
    void                           get_connect_host(std::shared_ptr<SnapmakerHost>& host);
    void                           set_connect_host(const std::shared_ptr<SnapmakerHost>& host);
    bool                           disconnect_current_machine(bool reload_printer_view = true);
    std::vector<DeviceInfo>        get_devices();
    bool                           get_device_info(const std::string& dev_id, DeviceInfo& info);
    void                           save_device_info(const DeviceInfo& info);
    void                           remove_device_info(const std::string& dev_id);
    void                           clear_device_info();

    // Selects the printer connected on Snapmaker's page for OrcaSlicer's filament sync, unless the preset names an
    // address itself. The sync reads the printer over the local network, whose address a connection through
    // Snapmaker's cloud does not have, so the printer is looked up there by its serial number.
    void select_for_filament_sync(const std::string& serial_number);

    // Puts Snapmaker's page in the Device tab if the selected printer has one.
    void show_device_page(bool reload);

    // The filament each toolhead prints, set on the pre-print page.
    std::unordered_map<int, int>&  filament_extruder_map() { return m_filament_extruder_map; }

    // Pages waiting for a change, by the web view they run in.
    using Subscribers = std::unordered_map<void*, std::weak_ptr<SSWCP_Instance>>;
    Subscribers m_recent_file_subscribers;
    Subscribers m_user_login_subscribers;
    Subscribers m_device_card_subscribers;
    Subscribers m_page_state_subscribers;
    Subscribers m_foreground_change_subscribers;
    Subscribers m_user_update_privacy_subscribers;
    std::vector<std::pair<std::pair<void*, std::weak_ptr<SSWCP_Instance>>, std::string>> m_cache_subscribers;

    void recent_file_notify(const nlohmann::json& data);
    void user_login_notify(const nlohmann::json& data);
    void device_card_notify(const nlohmann::json& data);
    void page_state_notify_webview(wxWebView* webview, const std::string& state);
    void notify_foreground_change(bool active);
    void cache_notify(const std::string& key, const nlohmann::json& data);
    void user_update_privacy_notify(bool agreed);

    WebDeviceDialog*   get_web_device_dialog() { return m_device_dialog; }
    void               set_web_device_dialog(WebDeviceDialog* dialog) { m_device_dialog = dialog; }
    WebPreprintDialog* get_web_preprint_dialog() { return m_preprint_dialog; }
    void               set_web_preprint_dialog(WebPreprintDialog* dialog) { m_preprint_dialog = dialog; }

    PageServer m_page_http_server;

private:
    SnapmakerApp() = default;

    void maybe_refresh_login();
    void restore_login();
    void silent_login();
    void send_account_to_home();
    void select_local_machine(const std::string& ip);
    void open_login(bool visible);
    void drop_hidden_login();
    void stop_silent_refresh();
    void load_devices();
    void store_devices();

    SnapmakerUser m_user;
    SMUserLogin*  m_login_dialog{nullptr};
    bool          m_login_showing{false};
    bool          m_refreshing{false};
    bool          m_restored_login{false};
    std::size_t   m_refresh_generation{0};
    std::chrono::system_clock::time_point m_last_refresh{};
    std::chrono::system_clock::time_point m_last_attempt{};
    std::unique_ptr<wxTimer>              m_check_timer;
    std::unique_ptr<wxTimer>              m_timeout_timer;

    std::mutex                       m_host_mutex;
    std::shared_ptr<SnapmakerHost>   m_host;
    std::mutex                       m_devices_mutex;
    std::map<std::string, DeviceInfo> m_devices;
    bool                             m_devices_loaded{false};
    std::unordered_map<int, int>     m_filament_extruder_map;

    WebDeviceDialog*   m_device_dialog{nullptr};
    WebPreprintDialog* m_preprint_dialog{nullptr};
    bool               m_started{false};
    bool               m_watches_activation{false};
};

} // namespace GUI
} // namespace Slic3r
