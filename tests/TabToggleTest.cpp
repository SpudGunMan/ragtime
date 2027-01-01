// On Windows the Globus toggle stays on top of the tab strip it is laid
// over (issue #318: once the window was resized, the strip drew itself over
// the toggle). wxWidgets leaves overlapping siblings unclipped there, so
// this asks Windows itself whether the strip may draw where the toggle is.
// Built for Windows only, and run under Wine in the full CI run. Wine makes
// no windows without a display: there it is skipped (exit 77).

#include <algorithm>
#include <cstdio>

#include <wx/app.h>
#include <wx/aui/auibook.h>
#include <wx/frame.h>
#include <wx/gdicmn.h>
#include <wx/init.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/msw/wrapwin.h>

#include "Check.h"
#include "TabBook.h"
#include "globus/GlobusToggle.h"

namespace
{

class TestApp : public wxApp
{
public:
    bool OnInit() override { return true; }
};

wxWindow* stripOf(TabBook* tabs)
{
    for (wxWindow* child : tabs->GetChildren())
    {
        if (wxDynamicCast(child, wxAuiTabCtrl) != nullptr) return child;
    }
    return nullptr;
}

// Whether the strip's own drawing would reach this point of the screen.
bool stripDraws(wxWindow* strip, const wxPoint& screen)
{
    const wxPoint at = strip->ScreenToClient(screen);
    HWND window = (HWND)strip->GetHandle();
    HDC dc = ::GetDC(window);
    const bool draws = ::PtVisible(dc, at.x, at.y) != 0;
    ::ReleaseDC(window, dc);
    return draws;
}

// As MainFrame::placeTabToggle puts it: the strip's right end.
void place(wxPanel* middle, wxWindow* strip, GlobusToggle* toggle)
{
    const wxSize size = toggle->GetBestSize();
    toggle->SetSize(middle->GetClientSize().x - size.x - 6, std::max(0, (strip->GetSize().y - size.y) / 2), size.x,
                    size.y);
    toggle->Raise();
}

} // namespace

int main(int argc, char** argv)
{
    HWND probe = ::CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    if (probe == nullptr)
    {
        std::printf("no display: skipped\n");
        return 77;
    }
    ::DestroyWindow(probe);

    wxApp::SetInstance(new TestApp);
    if (!wxEntryStart(argc, argv)) return 77;
    wxTheApp->CallOnInit();

    auto* frame = new wxFrame(nullptr, wxID_ANY, "tabs", wxPoint(0, 0), wxSize(640, 300));
    auto* middle = new wxPanel(frame);
    auto* tabs = new TabBook(middle);
    tabs->AddPage(new wxPanel(tabs), "Broadcast", true);
    tabs->AddPage(new wxPanel(tabs), "Files");
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(tabs, 1, wxEXPAND);
    middle->SetSizer(sizer);
    auto* toggle = new GlobusToggle(middle);
    frame->Show();
    frame->Layout();
    middle->Layout();

    wxWindow* strip = stripOf(tabs);
    CHECK(strip != nullptr);
    if (strip != nullptr)
    {
        for (int width : {640, 760, 520})
        {
            frame->SetSize(width, 300);
            place(middle, strip, toggle);
            const wxRect at = toggle->GetScreenRect();
            const wxPoint centre(at.x + at.width / 2, at.y + at.height / 2);
            CHECK(strip->GetScreenRect().Contains(centre));
            CHECK(!stripDraws(strip, centre));
            CHECK(stripDraws(strip, wxPoint(at.x - 4, centre.y)));
        }
        // Hidden, it leaves the strip whole.
        const wxRect at = toggle->GetScreenRect();
        toggle->Hide();
        CHECK(stripDraws(strip, wxPoint(at.x + at.width / 2, at.y + at.height / 2)));
    }

    const int result = ragtime_test::finish();
    frame->Destroy();
    wxEntryCleanup();
    return result;
}
