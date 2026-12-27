#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

namespace Slic3r { namespace GUI {

// Serves Snapmaker's web interface to the web views of this application.
//
// It listens on the loopback address only, answers only requests addressed to it by that name (so a web page
// elsewhere cannot reach it through a DNS name of its own), and hands out two things: the files of the bundled
// interface, and single files the application registered with file_url(), each under an unguessable name.
class PageServer
{
public:
    PageServer();
    ~PageServer();

    // Picks a free port, the last one used first: the interface keeps its login per address, port included.
    bool start(unsigned short preferred_port);
    void stop();

    unsigned short get_port() const { return m_port; }
    std::string    base_url() const;
    // An address the interface can download `path` (UTF-8) from until the server stops. Safe from any thread.
    std::string    file_url(const std::string& path);

    // The registered file a request path stands for, or the interface file, or an empty string. Public for the tests.
    std::string resolve(const std::string& target) const;

private:
    void accept();
    void serve(std::shared_ptr<boost::asio::ip::tcp::socket> socket);
    bool addressed_to_us(const std::string& host) const;

    boost::asio::io_context                         m_io;
    std::unique_ptr<boost::asio::ip::tcp::acceptor> m_acceptor;
    std::thread                                     m_thread;
    std::atomic<bool>                               m_running{false};
    unsigned short                                  m_port{0};
    mutable std::mutex                              m_files_mutex;
    std::unordered_map<std::string, std::string>    m_files; // token -> path
};

}} // namespace Slic3r::GUI
