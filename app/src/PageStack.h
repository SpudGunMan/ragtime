#ifndef RAGTIME_PAGE_STACK_H
#define RAGTIME_PAGE_STACK_H

#include <wx/simplebook.h>

// Pages in one place, one shown at a time, that change without taking the
// focus. wxSimplebook gives each page it shows the focus
// (wxSimplebook::DoShowPage), so the station list and Recent work changing
// from their hints to their rows at the first station heard took the keys
// from the entry line mid-word. Only when the page going away had the focus
// does the one that takes its place get it, so it isn't left on a hidden
// window.
class PageStack : public wxSimplebook
{
public:
    explicit PageStack(wxWindow* parent) : wxSimplebook(parent) {}

protected:
    // The old page is hidden first, then the new one shown.
    void DoShowPage(wxWindow* page, bool show) override
    {
        if (!show)
        {
            wxWindow* focus = wxWindow::FindFocus();
            hadFocus_ = focus != nullptr && (focus == page || page->IsDescendant(focus));
        }
        page->Show(show);
        if (show && hadFocus_)
        {
            hadFocus_ = false;
            page->SetFocus();
        }
    }

private:
    bool hadFocus_ = false;
};

#endif
