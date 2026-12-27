#include "SnapmakerApp.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <fstream>
#include <memory>
#include <string>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <boost/regex.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/system/error_code.hpp>
#include <wx/event.h>
#include <wx/webview.h>

#include "SSWCP.hpp"
#include "SnapmakerDevicePanel.hpp"
#include "SnapmakerHost.hpp"
#include "WebSMUserLoginDialog.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/DeviceCore/DevManager.h"
#include "slic3r/GUI/DeviceManager.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/Monitor.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/Utils/Bonjour.hpp"
#include "slic3r/Utils/Http.hpp"
#include "slic3r/Utils/NetworkAgentFactory.hpp"

namespace Slic3r { namespace GUI {

namespace {

// Set while the user is signed in, so the next start signs in again.
constexpr const char* SIGNED_IN_KEY = "snapmaker_signed_in";

// Fixed, because the pages' own storage belongs to their address. 13618 is OrcaSlicer's login callback and 13619 its
// MCP server.
constexpr unsigned short PAGE_PORT = 13628;

// Snapmaker's login lasts 24 hours and is renewed from the page's cookie well before that.
constexpr auto REFRESH_INTERVAL  = std::chrono::hours(12);
constexpr auto REFRESH_RETRY     = std::chrono::minutes(30);
constexpr int  REFRESH_TIMEOUT_MS = 120 * 1000;
constexpr int  REFRESH_CHECK_MS   = 5 * 60 * 1000;

boost::filesystem::path devices_path() { return boost::filesystem::path(data_dir()) / "snapmaker_devices.json"; }

// Every field of DeviceInfo with its name in Snapmaker's pages and in the saved list.
template<class Info, class Visitor> void visit_fields(Info& info, Visitor&& visit)
{
    visit("ip", info.ip);
    visit("dev_id", info.dev_id);
    visit("dev_name", info.dev_name);
    visit("model_name", info.model_name);
    visit("preset_name", info.preset_name);
    visit("connected", info.connected);
    visit("img", info.img);
    visit("nozzle_sizes", info.nozzle_sizes);
    visit("nozzle_volume_type", info.nozzle_volume_type);
    visit("sn", info.sn);
    visit("protocol", info.protocol);
    visit("api_key", info.api_key);
    visit("user", info.user);
    visit("password", info.password);
    visit("ca", info.ca);
    visit("cert", info.cert);
    visit("key", info.key);
    visit("clientId", info.clientId);
    visit("port", info.port);
    visit("link_mode", info.link_mode);
    visit("userid", info.userid);
    visit("id", info.id);
}

void notify(const SnapmakerApp::Subscribers& subscribers, const nlohmann::json& data)
{
    // A page can unsubscribe while it handles the message.
    const SnapmakerApp::Subscribers current = subscribers;
    for (const auto& subscriber : current)
        if (const std::shared_ptr<SSWCP_Instance> instance = subscriber.second.lock()) {
            instance->m_res_data = data;
            instance->send_to_js();
        }
}

} // namespace

std::string without_account_details(const std::string& text)
{
    // The value ends where the pages' two notations, JSON and Dart's "{name: value, …}", end it.
    static const boost::regex fields(
        R"re(\b((?:\w*token|authorization|cookie|password|api_?key|account|nickname|e?mail|cellphone|phone|avatar|icon|uid|userid|user_id|ca|cert|key)\\?"?\s*[:=]\s*)(\\"(?:[^"\\]|\\[^"])*\\"|"(?:[^"\\]|\\.)*"|[^,;&}\]\s"]+(?: [^,;&}\]\s":]+)*))re",
        boost::regex::perl | boost::regex::icase);
    static const boost::regex queries(R"re((https?://[^\s"?#]*)[?#][^\s"]*)re", boost::regex::perl | boost::regex::icase);
    static const boost::regex tokens(R"re(\beyJ[\w-]+\.[\w-]+(?:\.[\w-]*)?)re");
    try {
        std::string out = boost::regex_replace(text, tokens, "***");
        out             = boost::regex_replace(out, queries, "$1?***");
        return boost::regex_replace(out, fields, "$1***");
    } catch (const std::exception&) { // the expression gave up on a very long text
        return "(message left out)";
    }
}

void to_json(nlohmann::json& j, const DeviceInfo& info)
{
    j = nlohmann::json::object();
    visit_fields(info, [&j](const char* name, const auto& value) { j[name] = value; });
}

void from_json(const nlohmann::json& j, DeviceInfo& info)
{
    visit_fields(info, [&j](const char* name, auto& value) {
        const auto it = j.find(name);
        if (it == j.end())
            return;
        try {
            it->get_to(value);
        } catch (const nlohmann::json::exception&) {
            BOOST_LOG_TRIVIAL(warning) << "Snapmaker: ignoring the printer field " << name;
        }
    });
}

// ---------------------------------------------------------------------------------------------------------------------

void SnapmakerUser::set_user_login(bool login)
{
    m_login = login;
    SnapmakerApp::get().user_login_notify(state());
}

void SnapmakerUser::clear()
{
    m_name.clear();
    m_token.clear();
    m_icon_url.clear();
    m_id.clear();
    m_account.clear();
    m_login = false;
}

nlohmann::json SnapmakerUser::state() const
{
    if (!m_login)
        return {{"status", "offline"}};
    return {{"status", "online"}, {"nickname", m_name}, {"icon", m_icon_url}, {"token", m_token}, {"userid", m_id}, {"account", m_account}};
}

// ---------------------------------------------------------------------------------------------------------------------

SnapmakerApp& SnapmakerApp::get()
{
    static SnapmakerApp app;
    return app;
}

void SnapmakerApp::start()
{
    if (m_started)
        return;
    m_started = m_page_http_server.start(PAGE_PORT);
    if (!m_started)
        BOOST_LOG_TRIVIAL(error) << "Snapmaker: the page server did not start, Snapmaker's pages are not available";

    // The Device page reconnects to its printer and camera when the application comes back to the front.
    if (!m_watches_activation) {
        m_watches_activation = true;
        wxGetApp().Bind(wxEVT_ACTIVATE_APP, [](wxActivateEvent& event) {
            SnapmakerApp::get().notify_foreground_change(event.GetActive());
            event.Skip();
        });
    }
}

void SnapmakerApp::stop()
{
    m_check_timer.reset();
    m_timeout_timer.reset();
    if (m_login_dialog != nullptr) {
        m_login_dialog->Destroy();
        m_login_dialog = nullptr;
    }
    std::shared_ptr<SnapmakerHost> host;
    get_connect_host(host);
    if (host) {
        wxString message;
        host->disconnect(message, nlohmann::json::object());
        set_connect_host(nullptr);
    }
    m_page_http_server.stop();
    m_started = false;
}

std::string SnapmakerApp::base_url() { return m_page_http_server.base_url(); }

wxString SnapmakerApp::page_url(Page page)
{
    start();
    return localized_url(from_u8(base_url() + "/web/flutter_web/index.html?path=" + std::to_string(static_cast<int>(page))));
}

bool SnapmakerApp::is_page_url(const wxString& url) { return url.Contains("/web/flutter_web/"); }

wxString SnapmakerApp::localized_url(const wxString& url)
{
    wxString  address = url;
    const int locale  = address.Find("locale=");
    if (locale > 0)
        address = address.Left(locale - 1);

    AppConfig*  config = wxGetApp().app_config;
    std::string region = config->get_country_code();
    if (region.empty() || region == "Others")
        region = "US";
    address += address.Contains("?") ? "&" : "?";
    address += from_u8("locale=" + config->get_language_code() + "-" + region + "&dark_mode=" + config->get("dark_color_mode"));
    return address;
}

bool SnapmakerApp::handles_printer(const std::string& printer_model)
{
    return boost::algorithm::istarts_with(printer_model, "Snapmaker U1");
}

bool SnapmakerApp::china_region() { return wxGetApp().app_config->get_country_code() == "CN"; }

// Account -------------------------------------------------------------------------------------------------------------

void SnapmakerApp::request_login()
{
    stop_silent_refresh();
    open_login(true);
}

void SnapmakerApp::open_login(bool visible)
{
    drop_hidden_login();
    m_login_dialog = new SMUserLogin();
    if (!visible)
        return; // signs in from the page's cookie, then on_token_captured() removes it
    m_login_showing = true;
    m_login_dialog->ShowModal();
    m_login_showing = false;
}

void SnapmakerApp::drop_hidden_login()
{
    if (m_login_showing || m_login_dialog == nullptr)
        return;
    m_login_dialog->Destroy();
    m_login_dialog = nullptr;
}

void SnapmakerApp::request_logout()
{
    stop_silent_refresh();
    if (m_check_timer)
        m_check_timer->Stop();

    const std::string token = m_user.get_user_token();
    m_user.clear();
    wxGetApp().app_config->set_bool(SIGNED_IN_KEY, false);
    user_login_notify(m_user.state());
    if (token.empty())
        return;
    auto http = Http::post(china_region() ? "https://api.snapmaker.cn/api/oauth2/revoke" : "https://id.snapmaker.com/api/oauth2/revoke");
    http.form_add("token", token);
    http.on_error([](std::string, std::string error, unsigned status) {
        BOOST_LOG_TRIVIAL(warning) << "Snapmaker: signing out on the server failed: " << status << " " << error;
    });
    http.perform();
}

void SnapmakerApp::on_token_captured(std::size_t generation)
{
    if (!is_token_refresh_current(generation))
        return;
    wxGetApp().app_config->set_bool(SIGNED_IN_KEY, true);
    m_last_refresh = std::chrono::system_clock::now();
    m_refreshing   = false;
    if (m_timeout_timer)
        m_timeout_timer->Stop();
    if (!m_check_timer) {
        m_check_timer = std::make_unique<wxTimer>();
        m_check_timer->Bind(wxEVT_TIMER, [this](wxTimerEvent&) { maybe_refresh_login(); });
    }
    m_check_timer->Start(REFRESH_CHECK_MS);
    drop_hidden_login();
}

void SnapmakerApp::maybe_refresh_login()
{
    if (!m_user.is_user_login() || m_login_showing || m_refreshing)
        return;
    const auto now = std::chrono::system_clock::now();
    if (now - m_last_refresh < REFRESH_INTERVAL || now - m_last_attempt < REFRESH_RETRY)
        return;
    silent_login();
}

void SnapmakerApp::restore_login()
{
    if (m_restored_login || m_user.is_user_login() || m_login_showing || m_refreshing)
        return;
    m_restored_login = true;
    if (wxGetApp().app_config->get_bool(SIGNED_IN_KEY) && !wxGetApp().app_config->get_stealth_mode())
        silent_login();
}

bool SnapmakerApp::handle_home_command(const std::string& command)
{
    if (command == "get_snapmaker_login_info")
        wxGetApp().CallAfter([this] {
            send_account_to_home();
            restore_login();
        });
    else if (command == "homepage_snapmaker_login_or_register")
        wxGetApp().CallAfter([this] { request_login(); });
    else if (command == "homepage_snapmaker_logout")
        wxGetApp().CallAfter([this] { request_logout(); });
    else
        return false;
    return true;
}

void SnapmakerApp::send_account_to_home()
{
    nlohmann::json message = {{"command", "snapmaker_useroffline"}, {"sequence_id", "10001"}};
    if (m_user.is_user_login()) {
        message["command"] = "snapmaker_userlogin";
        message["data"]    = {{"avatar", m_user.get_user_icon_url()}, {"name", m_user.get_user_name()}, {"account", m_user.get_user_account()}};
    }
    // from_u8 and no Format: a name can hold any character.
    wxGetApp().run_script("window.postMessage(" + from_u8(message.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace)) + ")");
}

void SnapmakerApp::silent_login()
{
    m_last_attempt = std::chrono::system_clock::now();
    m_refreshing   = true;
    ++m_refresh_generation;
    if (!m_timeout_timer) {
        m_timeout_timer = std::make_unique<wxTimer>();
        m_timeout_timer->Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
            // The current token is kept, and the renewal is tried again later.
            stop_silent_refresh();
        });
    }
    m_timeout_timer->StartOnce(REFRESH_TIMEOUT_MS);
    open_login(false);
}

void SnapmakerApp::stop_silent_refresh()
{
    ++m_refresh_generation;
    m_refreshing = false;
    if (m_timeout_timer)
        m_timeout_timer->Stop();
    drop_hidden_login();
}

// Printer -------------------------------------------------------------------------------------------------------------

void SnapmakerApp::get_connect_host(std::shared_ptr<SnapmakerHost>& host)
{
    std::lock_guard<std::mutex> lock(m_host_mutex);
    host = m_host;
}

void SnapmakerApp::set_connect_host(const std::shared_ptr<SnapmakerHost>& host)
{
    std::lock_guard<std::mutex> lock(m_host_mutex);
    m_host = host;
}

void SnapmakerApp::select_for_filament_sync(const std::string& serial_number)
{
    if (serial_number.empty())
        return;
    // The lookup keeps itself alive until it ends.
    Bonjour("snapmaker")
        .set_txt_keys({"sn"})
        .set_retries(3)
        .set_timeout(5)
        .on_reply([serial_number, found = std::make_shared<std::atomic_bool>(false)](BonjourReply&& reply) {
            const auto sn = reply.txt_data.find("sn");
            if (wxGetApp().is_closing() || sn == reply.txt_data.end() || sn->second != serial_number || !reply.ip.is_v4() || found->exchange(true))
                return;
            wxGetApp().CallAfter([serial_number, ip = reply.ip.to_string()] {
                DeviceInfo info;
                if (get().get_device_info(serial_number, info) && info.connected)
                    get().select_local_machine(ip);
            });
        })
        .lookup();
}

void SnapmakerApp::select_local_machine(const std::string& ip)
{
    PresetBundle*  bundle  = wxGetApp().preset_bundle;
    DeviceManager* manager = wxGetApp().getDeviceManager();
    if (bundle == nullptr || manager == nullptr)
        return;
    Preset&           preset = bundle->printers.get_edited_preset();
    const std::string model  = preset.config.opt_string("printer_model");
    if (!handles_printer(model) || !preset.config.opt_string("print_host").empty() ||
        preset.config.opt_string("printer_agent") != SNAPMAKER_PRINTER_AGENT_ID)
        return;

    // Moonraker's port: the page connects to the printer's MQTT one.
    std::string    dev_id  = MachineObject::dev_id_from_address(ip, "7125");
    MachineObject* machine = manager->find_local_machine_for_host(SNAPMAKER_PRINTER_AGENT_ID, dev_id);
    if (machine == nullptr || DeviceManager::local_machine_needs_rebind(*machine, SNAPMAKER_PRINTER_AGENT_ID)) {
        const std::string model_id = preset.get_printer_type(bundle);
        BBLocalMachine    local;
        local.dev_id       = dev_id;
        local.dev_ip       = dev_id;
        local.dev_name     = dev_id;
        local.printer_type = model_id.empty() ? model : model_id;
        // The access code GUI_App::select_machine() gives a printer that has none.
        if (manager->insert_local_device(local, "lan", "free", "", "88888888") == nullptr) {
            BOOST_LOG_TRIVIAL(error) << "Snapmaker: the printer could not be selected for the filament sync";
            return;
        }
    }
    if (manager->set_selected_machine(dev_id))
        MonitorPanel::on_machine_selected(manager->get_selected_machine());
}

bool SnapmakerApp::disconnect_current_machine(bool reload_printer_view)
{
    std::shared_ptr<SnapmakerHost> host;
    get_connect_host(host);
    if (host) {
        wxString message;
        host->disconnect(message, nlohmann::json::object());
    }
    wxGetApp().CallAfter([this, reload_printer_view] {
        for (DeviceInfo& device : get_devices())
            if (device.connected) {
                device.connected = false;
                save_device_info(device);
            }
        set_connect_host(nullptr);
        device_card_notify(get_devices());
        if (reload_printer_view)
            if (SnapmakerDevicePanel* panel = SnapmakerDevicePanel::if_built())
                panel->reload();
    });
    return true;
}

void SnapmakerApp::load_devices()
{
    if (m_devices_loaded)
        return;
    m_devices_loaded = true;
    boost::nowide::ifstream in(devices_path().string());
    if (!in)
        return;
    try {
        for (DeviceInfo device : nlohmann::json::parse(in).get<std::vector<DeviceInfo>>()) {
            device.connected          = false; // from the last run
            m_devices[device.dev_id] = std::move(device);
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "Snapmaker: the list of printers could not be read: " << e.what();
    }
}

void SnapmakerApp::store_devices()
{
    std::vector<DeviceInfo> devices;
    for (const auto& entry : m_devices)
        devices.push_back(entry.second);
    boost::nowide::ofstream out(devices_path().string(), std::ios::trunc);
    out << nlohmann::json(devices).dump(4);
    // A printer paired on the local network is saved with its password.
    boost::system::error_code ec;
    boost::filesystem::permissions(devices_path(), boost::filesystem::owner_read | boost::filesystem::owner_write, ec);
    if (!out)
        BOOST_LOG_TRIVIAL(error) << "Snapmaker: the list of printers could not be saved";
}

std::vector<DeviceInfo> SnapmakerApp::get_devices()
{
    std::lock_guard<std::mutex> lock(m_devices_mutex);
    load_devices();
    std::vector<DeviceInfo> devices;
    for (const auto& entry : m_devices)
        devices.push_back(entry.second);
    return devices;
}

bool SnapmakerApp::get_device_info(const std::string& dev_id, DeviceInfo& info)
{
    std::lock_guard<std::mutex> lock(m_devices_mutex);
    load_devices();
    const auto it = m_devices.find(dev_id);
    if (it == m_devices.end())
        return false;
    info = it->second;
    return true;
}

void SnapmakerApp::save_device_info(const DeviceInfo& info)
{
    std::lock_guard<std::mutex> lock(m_devices_mutex);
    load_devices();
    m_devices[info.dev_id] = info;
    store_devices();
}

void SnapmakerApp::remove_device_info(const std::string& dev_id)
{
    std::lock_guard<std::mutex> lock(m_devices_mutex);
    load_devices();
    if (m_devices.erase(dev_id) != 0)
        store_devices();
}

void SnapmakerApp::clear_device_info()
{
    std::lock_guard<std::mutex> lock(m_devices_mutex);
    m_devices_loaded = true;
    m_devices.clear();
    store_devices();
}

void SnapmakerApp::show_device_page(bool reload)
{
    if (MainFrame* frame = wxGetApp().mainframe)
        frame->show_device(wxGetApp().preset_bundle->use_bbl_device_tab());
    if (reload)
        if (SnapmakerDevicePanel* panel = SnapmakerDevicePanel::if_built())
            panel->reload();
}

// Pages ---------------------------------------------------------------------------------------------------------------

void SnapmakerApp::recent_file_notify(const nlohmann::json& data) { notify(m_recent_file_subscribers, data); }
void SnapmakerApp::user_login_notify(const nlohmann::json& data)
{
    send_account_to_home();
    notify(m_user_login_subscribers, data);
}
void SnapmakerApp::device_card_notify(const nlohmann::json& data) { notify(m_device_card_subscribers, data); }

void SnapmakerApp::page_state_notify_webview(wxWebView* webview, const std::string& state)
{
    const auto it = m_page_state_subscribers.find(webview);
    if (it != m_page_state_subscribers.end())
        notify({*it}, {{"state", state}});
}

void SnapmakerApp::notify_foreground_change(bool active)
{
    if (active)
        maybe_refresh_login();
    notify(m_foreground_change_subscribers, {{"state", active}});
}

void SnapmakerApp::cache_notify(const std::string& key, const nlohmann::json& data)
{
    const auto subscribers = m_cache_subscribers;
    for (const auto& subscriber : subscribers)
        if (subscriber.second == key)
            if (const std::shared_ptr<SSWCP_Instance> instance = subscriber.first.second.lock()) {
                instance->m_res_data = {{key, data}};
                instance->send_to_js();
            }
}

void SnapmakerApp::user_update_privacy_notify(bool agreed)
{
    wxGetApp().app_config->set_bool("snapmaker_privacy_agreed", agreed);
    notify(m_user_update_privacy_subscribers, {{"privacy_policy_isagree", agreed}});
}

}} // namespace Slic3r::GUI
