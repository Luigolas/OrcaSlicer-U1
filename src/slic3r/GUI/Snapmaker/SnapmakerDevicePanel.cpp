#include "SnapmakerDevicePanel.hpp"

#include <wx/sizer.h>
#include <wx/utils.h>
#include <wx/webview.h>

#include "SSWCP.hpp"
#include "SnapmakerApp.hpp"
#include "slic3r/GUI/Widgets/WebView.hpp"

namespace Slic3r { namespace GUI {

SnapmakerDevicePanel::SnapmakerDevicePanel(wxWindow* parent) : wxPanel(parent)
{
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    m_browser   = WebView::CreateWebView(this, SnapmakerApp::get().page_url(SnapmakerApp::Page::Device));
    if (m_browser != nullptr) {
        sizer->Add(m_browser, 1, wxEXPAND);
        Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &SnapmakerDevicePanel::on_script_message, this, m_browser->GetId());
        Bind(wxEVT_WEBVIEW_NEWWINDOW, &SnapmakerDevicePanel::on_new_window, this, m_browser->GetId());
    }
    SetSizer(sizer);
}

SnapmakerDevicePanel::~SnapmakerDevicePanel()
{
    if (m_browser != nullptr)
        SSWCP::on_webview_delete(m_browser);
}

void SnapmakerDevicePanel::reload()
{
    if (m_browser != nullptr)
        m_browser->LoadURL(SnapmakerApp::get().page_url(SnapmakerApp::Page::Device));
}

void SnapmakerDevicePanel::on_script_message(wxWebViewEvent& event)
{
    SSWCP::handle_web_message(std::string(event.GetString().ToUTF8()), m_browser);
}

void SnapmakerDevicePanel::on_new_window(wxWebViewEvent& event) { wxLaunchDefaultBrowser(event.GetURL()); }

}} // namespace Slic3r::GUI
