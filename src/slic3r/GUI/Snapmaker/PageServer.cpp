#include "PageServer.hpp"

#include <cstdint>
#include <exception>
#include <utility>

#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/socket_base.hpp>
#include <boost/beast/core/error.hpp>
#include <boost/beast/core/file_base.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/core/string_type.hpp>
#include <boost/beast/http.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>

#include "libslic3r/Utils.hpp"
#include "slic3r/Utils/Http.hpp"

namespace Slic3r { namespace GUI {

namespace {

namespace beast = boost::beast;
namespace http  = boost::beast::http;
using tcp       = boost::asio::ip::tcp;

constexpr const char* FILE_PREFIX     = "/file/";
// Below resources_dir(): the interface, and the printer pictures it shows.
constexpr const char* WEB_PREFIX      = "/web/flutter_web/";
constexpr const char* PROFILES_PREFIX = "/profiles/";

bool starts_with(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }

const char* mime_type(const std::string& path)
{
    const size_t      dot = path.rfind('.');
    const std::string ext = dot == std::string::npos ? std::string() : path.substr(dot + 1);
    if (ext == "html")
        return "text/html; charset=utf-8";
    if (ext == "js")
        return "application/javascript; charset=utf-8";
    if (ext == "css")
        return "text/css; charset=utf-8";
    if (ext == "json")
        return "application/json";
    if (ext == "wasm")
        return "application/wasm";
    if (ext == "png")
        return "image/png";
    if (ext == "svg")
        return "image/svg+xml";
    if (ext == "jpg" || ext == "jpeg")
        return "image/jpeg";
    if (ext == "ttf")
        return "font/ttf";
    if (ext == "otf")
        return "font/otf";
    if (ext == "woff2")
        return "font/woff2";
    return "application/octet-stream";
}

// Snapmaker's page loads the PostHog usage tracker from a CDN. An object that accepts every call takes its place, so
// the interface runs without it and nothing is sent.
std::string without_tracker(std::string html)
{
    static const std::string begin = "<script src=\"https://cdn.jsdelivr.net/npm/posthog-js";
    static const std::string end   = "</script>";
    const size_t             from  = html.find(begin);
    if (from == std::string::npos)
        return html;
    const size_t to = html.find(end, from);
    if (to == std::string::npos)
        return html;
    return html.replace(from, to + end.size() - from,
                        "<script>window.posthog=new Proxy(function(){},{get:(t,k)=>k===Symbol.toPrimitive?()=>'':window.posthog,"
                        "apply:()=>undefined});</script>");
}

} // namespace

PageServer::PageServer() = default;

PageServer::~PageServer() { stop(); }

std::string PageServer::base_url() const { return "http://127.0.0.1:" + std::to_string(m_port); }

bool PageServer::start(unsigned short preferred_port)
{
    if (m_running)
        return true;

    for (unsigned short port : {preferred_port, static_cast<unsigned short>(0)}) {
        try {
            m_acceptor = std::make_unique<tcp::acceptor>(m_io);
            const tcp::endpoint endpoint(boost::asio::ip::address_v4::loopback(), port);
            m_acceptor->open(endpoint.protocol());
#ifndef _WIN32
            // On Windows this option would let another program share the port.
            m_acceptor->set_option(boost::asio::socket_base::reuse_address(true));
#endif
            m_acceptor->bind(endpoint);
            m_acceptor->listen();
            m_port    = m_acceptor->local_endpoint().port();
            m_running = true;
            break;
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Snapmaker page server: port " << port << " is not available: " << e.what();
            m_acceptor.reset();
        }
    }
    if (!m_running)
        return false;

    accept();
    m_thread = std::thread([this] { m_io.run(); });
    BOOST_LOG_TRIVIAL(info) << "Snapmaker page server: listening on " << base_url();
    return true;
}

void PageServer::stop()
{
    if (!m_running.exchange(false))
        return;
    m_io.stop();
    if (m_thread.joinable())
        m_thread.join();
    m_acceptor.reset();
    m_io.restart();
    std::lock_guard<std::mutex> lock(m_files_mutex);
    m_files.clear();
}

std::string PageServer::file_url(const std::string& path)
{
    const std::string token = boost::uuids::to_string(boost::uuids::random_generator()());
    {
        std::lock_guard<std::mutex> lock(m_files_mutex);
        m_files[token] = path;
    }
    return base_url() + FILE_PREFIX + token + "/" + Http::url_encode(boost::filesystem::path(path).filename().string());
}

std::string PageServer::resolve(const std::string& target) const
{
    const std::string path = Http::url_decode(target.substr(0, target.find_first_of("?#")));
    if (starts_with(path, FILE_PREFIX)) {
        const std::string rest  = path.substr(std::char_traits<char>::length(FILE_PREFIX));
        const std::string token = rest.substr(0, rest.find('/'));

        std::lock_guard<std::mutex> lock(m_files_mutex);
        const auto                  it = m_files.find(token);
        return it == m_files.end() ? std::string() : it->second;
    }
    if (!(starts_with(path, WEB_PREFIX) || starts_with(path, PROFILES_PREFIX)) || path.find("..") != std::string::npos ||
        path.find('\\') != std::string::npos)
        return {};
    return resources_dir() + path;
}

bool PageServer::addressed_to_us(const std::string& host) const
{
    const std::string port = ":" + std::to_string(m_port);
    return host == "127.0.0.1" + port || host == "localhost" + port;
}

void PageServer::accept()
{
    auto socket = std::make_shared<tcp::socket>(m_io);
    m_acceptor->async_accept(*socket, [this, socket](const beast::error_code& error) {
        if (!m_running)
            return;
        if (!error)
            serve(socket);
        accept();
    });
}

void PageServer::serve(std::shared_ptr<tcp::socket> socket)
{
    struct Session
    {
        beast::flat_buffer                  buffer;
        http::request<http::empty_body>     request;
        http::response<http::file_body>     file;
        http::response<http::string_body>   text;
    };
    auto session = std::make_shared<Session>();

    http::async_read(*socket, session->buffer, session->request, [this, socket, session](const beast::error_code& error, std::size_t) {
        if (error || !m_running)
            return;

        const auto& request = session->request;
        const auto  finish  = [this, socket, session](const beast::error_code& write_error, std::size_t) {
            if (!write_error && session->request.keep_alive())
                serve(socket);
        };
        const auto reply = [&](http::status status, const char* type, std::string body) {
            auto& response = session->text;
            response.version(request.version());
            response.result(status);
            response.set(http::field::content_type, type);
            response.set(http::field::cache_control, "no-cache");
            response.keep_alive(request.keep_alive());
            response.body() = std::move(body);
            response.prepare_payload();
            http::async_write(*socket, response, finish);
        };

        if (!addressed_to_us(std::string(request[http::field::host])))
            return reply(http::status::forbidden, "text/plain", "Forbidden");
        if (request.method() != http::verb::get)
            return reply(http::status::method_not_allowed, "text/plain", "Method not allowed");

        const std::string path = resolve(std::string(request.target()));
        if (path.empty())
            return reply(http::status::not_found, "text/plain", "Not found");

        if (path.size() > 5 && path.compare(path.size() - 5, 5, ".html") == 0) {
            boost::nowide::ifstream in(path, std::ios::binary);
            if (!in)
                return reply(http::status::not_found, "text/plain", "Not found");
            return reply(http::status::ok, mime_type(path),
                         without_tracker(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>())));
        }

        auto&             response = session->file;
        beast::error_code open_error;
        response.body().open(path.c_str(), beast::file_mode::scan, open_error);
        if (open_error)
            return reply(http::status::not_found, "text/plain", "Not found");
        response.version(request.version());
        response.result(http::status::ok);
        response.set(http::field::content_type, mime_type(path));
        response.set(http::field::cache_control, "no-cache");
        response.keep_alive(request.keep_alive());
        response.prepare_payload();
        http::async_write(*socket, response, finish);
    });
}

}} // namespace Slic3r::GUI
