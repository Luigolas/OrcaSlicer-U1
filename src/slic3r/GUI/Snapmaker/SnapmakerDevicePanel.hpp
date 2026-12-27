#pragma once

#include <wx/event.h>
#include <wx/panel.h>
#include <wx/string.h>

#include "slic3r/GUI/Lazy.hpp"

class wxWebView;
class wxWebViewEvent;

namespace Slic3r { namespace GUI {

// The Device tab of a Snapmaker printer: Snapmaker's own page, with its printer list, camera, controls and login.
class SnapmakerDevicePanel : public wxPanel, public LazyInstance<SnapmakerDevicePanel>
{
public:
    explicit SnapmakerDevicePanel(wxWindow* parent);
    ~SnapmakerDevicePanel() override;

    // Loads the page again, for a printer or a language that changed.
    void reload();

private:
    void on_script_message(wxWebViewEvent& event);
    void on_new_window(wxWebViewEvent& event);

    wxWebView* m_browser{nullptr};
};

}} // namespace Slic3r::GUI
