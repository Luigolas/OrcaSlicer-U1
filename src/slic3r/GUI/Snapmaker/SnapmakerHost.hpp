#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <wx/string.h>

#include "slic3r/Utils/PrintHost.hpp"

namespace Slic3r {

class DynamicPrintConfig;

// How a Snapmaker printer is reached. The values are Snapmaker's: its pages and saved printers use the numbers.
enum class SnapmakerProtocol : int { MoonrakerHttp = 15, MoonrakerMqtt = 14 };

// What Snapmaker's pages ask of a printer beyond uploading a file. The names are Snapmaker's, spelling included, so
// the ported code stays close to its original. A connection that lacks a command does nothing.
class SnapmakerHost : public PrintHost
{
public:
    // The caller owns the result.
    static SnapmakerHost* create(DynamicPrintConfig* config, SnapmakerProtocol protocol, bool change_engine = true);

    const std::function<void()>& connection_lost_callback() const { return m_connection_lost_cb; }
    virtual void set_connection_lost(std::function<void()> callback) { m_connection_lost_cb = std::move(callback); }

    virtual bool send_gcodes(const std::vector<std::string>& codes, std::string& extraInfo) { return false; }

    virtual bool get_machine_info(const std::vector<std::pair<std::string, std::vector<std::string>>>& targets, nlohmann::json& response) { return false; }

    virtual void async_get_system_info(std::function<void(const nlohmann::json& response)> callback){}

    virtual void async_server_files_get_status(std::function<void(const nlohmann::json& response)> callback) {}

    virtual void async_get_machine_info(const std::vector<std::pair<std::string, std::vector<std::string>>>& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_get_device_info(std::function<void(const nlohmann::json& response)>) {}

    virtual void async_get_machine_objects(std::function<void(const nlohmann::json& response)>) {}

    virtual void async_get_printer_info(std::function<void(const nlohmann::json& response)>) {}

    virtual void async_set_machine_subscribe_filter(const std::vector<std::pair<std::string, std::vector<std::string>>>& targets,
                                                    std::function<void(const nlohmann::json& response)>                  callback) {}

    virtual void async_unsubscribe_machine_info(const std::string& hash, std::function<void(const nlohmann::json&)>) {}

    virtual void async_subscribe_machine_info(const std::string& hash, std::function<void(const nlohmann::json&)>) {}

    virtual void async_send_gcodes(const std::vector<std::string>& scripts, std::function<void(const nlohmann::json&)>) {}

    virtual void async_start_print_job(const std::string& filename, std::function<void(const nlohmann::json&)>) {}

    virtual void async_pause_print_job(std::function<void(const nlohmann::json&)>) {}

    virtual void async_resume_print_job(std::function<void(const nlohmann::json&)>) {}

    virtual void async_cancel_print_job(std::function<void(const nlohmann::json&)>) {}

    virtual void test_async_wcp_mqtt_moonraker(const nlohmann::json& mqtt_request_params, std::function<void(const nlohmann::json&)>) {}

    virtual bool connect(wxString& msg, const nlohmann::json& params) { return false; }

    virtual bool disconnect(wxString& msg, const nlohmann::json& params) { return true; }

    virtual bool check_sn_arrived() { return false; };

    // system
    virtual void async_machine_files_roots(std::function<void(const nlohmann::json& response)>) {}

    virtual void async_machine_files_metadata(const std::string& filename, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_machine_files_thumbnails(const std::string& filename, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_server_client_manager_set_userinfo(const nlohmann::json& user, std::function<void(const nlohmann::json& response)>) {}
    virtual void async_machine_files_directory(const std::string& path, bool extend, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_camera_start(const std::string& domain, int interval, bool expect_pw, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_canmera_stop(const std::string& domain, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_delete_machine_file(const std::string& path, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_pull_cloud_file(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>){}

    virtual void async_start_cloud_print(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_start_local_print(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_machine_heartbeat(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_cancel_pull_cloud_file(std::function<void(const nlohmann::json& response)>) {}

    virtual void async_set_device_name(const std::string& device_name, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_control_led(const std::string& name, int white, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_control_print_speed(int percentage, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_bedmesh_abort_probe_mesh(std::function<void(const nlohmann::json& response)>) {}

    virtual void async_controlPurifier(int fan_speed, int delay_time, int work_time, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_controlPurifier(const nlohmann::json& params, std::function<void(const nlohmann::json& response)> callback) {}

    virtual void async_control_main_fan(int speed, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_control_generic_fan(const std::string& name, int speed, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_control_bed_temp(int temp, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_control_extruder_temp(int temp, int index, int map, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_files_thumbnails_base64(const std::string& path, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_exception_query(std::function<void(const nlohmann::json& response)>) {}

    virtual void async_get_file_page_list(const std::string& root, int files_per_page, int page_number, std::function<void(const nlohmann::json& response)>){}

    virtual void async_upload_camera_timelapse(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_upload_timelapse_instance(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_delete_camera_timelapse(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_get_timelapse_instance(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_get_userdata_space(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    virtual void async_defect_detaction_config(const nlohmann::json& targets, std::function<void(const nlohmann::json& response)>) {}

    // set auth info
    virtual void set_auth_info(const nlohmann::json& info){}

    virtual nlohmann::json get_auth_info() { return nlohmann::json::object(); }

private:
    std::function<void()> m_connection_lost_cb;
};

} // namespace Slic3r
