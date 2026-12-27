#include <catch2/catch_all.hpp>

#include <string>

#include <boost/asio/connect.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/http.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/Snapmaker/PageServer.hpp"
#include "slic3r/GUI/Snapmaker/SnapmakerApp.hpp"

using namespace Slic3r;
using namespace Slic3r::GUI;

namespace {

namespace fs   = boost::filesystem;
namespace http = boost::beast::http;

// A resources folder with one page of the interface, in place for the life of the object.
struct Resources
{
    fs::path    dir      = fs::temp_directory_path() / fs::unique_path("snapmaker_pages_%%%%%%%%");
    std::string previous = resources_dir();

    Resources()
    {
        fs::create_directories(dir / "web" / "flutter_web");
        write("web/flutter_web/index.html",
              "<head><script src=\"https://cdn.jsdelivr.net/npm/posthog-js@1/dist/array.js\"></script><title>Page</title></head>");
        write("secret.txt", "secret");
        set_resources_dir(dir.string());
    }
    ~Resources()
    {
        set_resources_dir(previous);
        boost::system::error_code ignored;
        fs::remove_all(dir, ignored);
    }
    void write(const std::string& name, const std::string& text) const
    {
        boost::nowide::ofstream((dir / name).string(), std::ios::binary) << text;
    }
};

http::response<http::string_body> get(unsigned short port, const std::string& target, const std::string& host)
{
    boost::asio::io_context      io;
    boost::asio::ip::tcp::socket socket(io);
    socket.connect({boost::asio::ip::address_v4::loopback(), port});
    http::request<http::empty_body> request(http::verb::get, target, 11);
    request.set(http::field::host, host);
    request.keep_alive(false);
    http::write(socket, request);
    boost::beast::flat_buffer         buffer;
    http::response<http::string_body> response;
    http::read(socket, buffer, response);
    return response;
}

} // namespace

TEST_CASE("Snapmaker's page server hands out only the interface and registered files", "[SnapmakerPages]")
{
    Resources  resources;
    PageServer server;
    REQUIRE(server.start(0));

    CHECK(server.resolve("/web/flutter_web/index.html?path=2") == resources_dir() + "/web/flutter_web/index.html");

    const std::string target = GENERATE("/secret.txt", "/web/flutter_web/../../secret.txt", "/web/flutter_web/%2e%2e/%2e%2e/secret.txt",
                                        "/web/flutter_web/..%5c..%5csecret.txt", "/localfile//etc/passwd", "/file/not-registered/secret.txt",
                                        "/file//etc/passwd", "/");
    INFO(target);
    CHECK(server.resolve(target).empty());
    CHECK(get(server.get_port(), target, "127.0.0.1:" + std::to_string(server.get_port())).result() == http::status::not_found);
}

TEST_CASE("Snapmaker's page server serves a registered file until it stops", "[SnapmakerPages]")
{
    Resources  resources;
    PageServer server;
    REQUIRE(server.start(0));

    const std::string url    = server.file_url((resources.dir / "secret.txt").string());
    const std::string target = url.substr(server.base_url().size());
    const std::string host   = "127.0.0.1:" + std::to_string(server.get_port());
    CHECK(get(server.get_port(), target, host).body() == "secret");

    server.stop();
    CHECK(server.resolve(target).empty());
}

TEST_CASE("Snapmaker's page server refuses a request made through another host name", "[SnapmakerPages]")
{
    Resources  resources;
    PageServer server;
    REQUIRE(server.start(0));

    const std::string port = ":" + std::to_string(server.get_port());
    const std::string page = "/web/flutter_web/index.html";
    CHECK(get(server.get_port(), page, "localhost" + port).result() == http::status::ok);
    CHECK(get(server.get_port(), page, "attacker.example" + port).result() == http::status::forbidden);
}

TEST_CASE("Snapmaker's pages are served without their usage tracker", "[SnapmakerPages]")
{
    Resources  resources;
    PageServer server;
    REQUIRE(server.start(0));

    const std::string body = get(server.get_port(), "/web/flutter_web/index.html", "localhost:" + std::to_string(server.get_port())).body();
    CHECK(body.find("posthog-js") == std::string::npos);
    CHECK(body.find("<title>Page</title>") != std::string::npos);
}

TEST_CASE("A saved Snapmaker printer keeps its fields and ignores a broken one", "[SnapmakerPages]")
{
    DeviceInfo info;
    info.dev_id       = "SN1";
    info.nozzle_sizes = {"0.4", "0.4", "0.4", "0.4"};
    info.port         = 1884;

    nlohmann::json saved = info;
    saved["dev_name"]    = 5;
    saved.erase("ip");

    const DeviceInfo loaded = saved.get<DeviceInfo>();
    CHECK(loaded.dev_id == "SN1");
    CHECK(loaded.nozzle_sizes == info.nozzle_sizes);
    CHECK(loaded.port == 1884);
    CHECK(loaded.dev_name.empty());
    CHECK(loaded.ip.empty());
}

TEST_CASE("Snapmaker's page is for the U1 only", "[SnapmakerPages]")
{
    CHECK(SnapmakerApp::handles_printer("Snapmaker U1"));
    CHECK_FALSE(SnapmakerApp::handles_printer("Snapmaker J1"));
    CHECK_FALSE(SnapmakerApp::handles_printer("Generic Klipper Printer"));
}

TEST_CASE("Snapmaker's pages log no account details", "[SnapmakerPages]")
{
    CHECK(without_account_details("loginUser: {nickname: Ana Ruiz, email: ana@example.com, status: online, token: abc.DEF-123, "
                                  "token_type: Bearer, userid: 42}") ==
          "loginUser: {nickname: ***, email: ***, status: online, token: ***, token_type: Bearer, userid: ***}");
    CHECK(without_account_details(R"({"ip":"10.0.0.5","api_key":"k\"1","access_token" : "t","sn":"SN1"})") ==
          R"({"ip":"10.0.0.5","api_key":***,"access_token" : ***,"sn":"SN1"})");
    CHECK(without_account_details(R"("{\"token\":\"a b\",\"sn\":\"SN1\"}")") == R"("{\"token\":***,\"sn\":\"SN1\"}")");
    CHECK(without_account_details("failed: https://id.snapmaker.com/done?token=abc&x=1 (404)") ==
          "failed: https://id.snapmaker.com/done?*** (404)");
    CHECK(without_account_details("header eyJhbGciOi.eyJzdWIi.c2ln sent") == "header *** sent");
    CHECK(without_account_details("getConnectedMachine is null, timeout: 3s") == "getConnectedMachine is null, timeout: 3s");
}
