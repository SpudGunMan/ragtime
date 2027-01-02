// Typing goes on in an entry while the station list and Recent work beside
// it fill and empty. Each shows a hint until it has a row, and changing
// from the hint to the rows took the keys away from the entry: the first
// station heard stopped the operator mid-word.
#include <cstdint>
#include <cstdio>
#include <string>

#include <wx/app.h>
#include <wx/frame.h>
#include <wx/htmllbox.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>
#include <wx/utils.h>

#include "Check.h"
#include "RecentWorkPane.h"
#include "StationList.h"

class KeepsFocusTestApp : public wxApp
{
public:
    bool OnInit() override { return true; }
};

wxIMPLEMENT_APP_NO_MAIN(KeepsFocusTestApp);

void settle()
{
    for (int i = 0; i < 10; i++)
    {
        wxTheApp->ProcessPendingEvents();
        wxYield();
        wxMilliSleep(10);
    }
}

wxHtmlListBox* findList(wxWindow* parent)
{
    if (auto* list = wxDynamicCast(parent, wxHtmlListBox)) return list;
    for (wxWindow* child : parent->GetChildren())
        if (auto* list = findList(child)) return list;
    return nullptr;
}

ragtime::radio::RecentWork oneRow()
{
    ragtime::radio::WorkRow row;
    row.call = "W1AW";
    row.heardDays = 1;
    ragtime::radio::RecentWork work;
    work.rows.push_back(row);
    return work;
}

int main(int argc, char** argv)
{
    if (!wxEntryStart(argc, argv) || !wxTheApp->CallOnInit()) return 77;
    auto* frame = new wxFrame(nullptr, wxID_ANY, "Keeps the focus", wxDefaultPosition, wxSize(640, 480));
    ragtime::broadcast::Stations stations;
    auto* list = new StationList(frame, stations);
    auto* recent = new RecentWorkPane(frame);
    auto* entry = new wxTextCtrl(frame, wxID_ANY);
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(list, 1, wxEXPAND);
    sizer->Add(recent, 1, wxEXPAND);
    sizer->Add(entry, 0, wxEXPAND);
    frame->SetSizer(sizer);
    frame->Show();
    frame->Raise();
    settle();

    entry->SetFocus();
    settle();
    if (wxWindow::FindFocus() != entry)
    {
        // A desktop that gives a test's window no keys can't show this.
        std::printf("skipped: the window never got the focus\n");
        return 77;
    }
    entry->WriteText("half a wo");

    // The first station heard, then the list emptied again.
    uint64_t now = 1000;
    CHECK(stations.heard("W1AW", now));
    list->refresh(now);
    settle();
    CHECK(wxWindow::FindFocus() == entry);
    stations.clear();
    list->refresh(now);
    settle();
    CHECK(wxWindow::FindFocus() == entry);

    // Recent work's first row, then none.
    recent->setWork(oneRow(), now);
    settle();
    CHECK(wxWindow::FindFocus() == entry);
    recent->setWork({}, now);
    settle();
    CHECK(wxWindow::FindFocus() == entry);

    // Globus off and on: the table and the narrow list.
    CHECK(stations.heard("W1AW", now));
    list->setNarrow(false);
    settle();
    CHECK(wxWindow::FindFocus() == entry);
    list->setNarrow(true);
    settle();
    CHECK(wxWindow::FindFocus() == entry);
    CHECK_EQ(entry->GetValue().utf8_string(), std::string("half a wo"));
    CHECK_EQ(entry->GetInsertionPoint(), entry->GetLastPosition());

    // Keys that were in the list stay with what takes its place, not with a
    // hidden window.
    wxWindow* narrow = findList(list);
    CHECK(narrow != nullptr);
    if (narrow != nullptr)
    {
        narrow->SetFocus();
        settle();
        CHECK(wxWindow::FindFocus() == narrow);
        list->setNarrow(false);
        settle();
        wxWindow* focus = wxWindow::FindFocus();
        CHECK(focus != nullptr && focus != narrow && list->IsDescendant(focus));
    }

    frame->Destroy();
    wxTheApp->ProcessPendingEvents();
    wxEntryCleanup();
    return ragtime_test::finish();
}
