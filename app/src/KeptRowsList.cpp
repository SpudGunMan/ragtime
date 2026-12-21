#include "KeptRowsList.h"

#include "Html.h"

KeptRowsList::KeptRowsList(wxWindow* parent, long style)
    : wxHtmlListBox(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, style)
{
    // The font held, not looked up: with none set, wxGTK asks the theme
    // for a list's default font by making a GTK tree view and throwing it
    // away, on every GetFont and every GetTextExtent the rows make.
    SetFont(GetFont());
    // wx leaves its count of visible rows unset until the first
    // SetItemCount, and a paint or a focus walks that many rows. Cocoa can
    // send either before the first size event, so the count is set here.
    SetItemCount(0);
}

wxString KeptRowsList::OnGetItemMarkup(size_t n) const
{
    wxString html = listText(rowHtml(n), IsSelected(n));
    if (n >= kept_.size()) kept_.resize(n + 1);
    kept_[n] = html;
    return html;
}

void KeptRowsList::showRows(size_t count)
{
    if (count != GetItemCount())
    {
        kept_.clear();
        SetItemCount(count);
        RefreshAll();
        return;
    }
    if (kept_.size() > count) kept_.resize(count);
    // A row wx hasn't built yet is built from scratch when it is wanted.
    for (size_t n = 0; n < kept_.size(); n++)
    {
        if (kept_[n].empty()) continue;
        if (listText(rowHtml(n), IsSelected(n)) != kept_[n]) RefreshRow(n);
    }
}
