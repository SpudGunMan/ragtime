#include "LateStrip.h"

#include <wx/button.h>
#include <wx/intl.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "Html.h"
#include "Language.h"
#include "Theme.h"

LateStrip::LateStrip(wxWindow* parent) : wxPanel(parent, wxID_ANY)
{
    followThemeBackground(this, wxSYS_COLOUR_BTNFACE);
    // Cut short in a narrow tab, so the buttons keep their room.
    label_ = new wxStaticText(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                              wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
    followThemeText(label_, accentText);
    label_->SetToolTip(_("It came after lines sent later, so it went in its place above them."));
    auto* show = new wxButton(this, wxID_ANY, _("Show"));
    show->SetToolTip(_("Jump to the message that came late"));
    auto* close = new wxButton(this, wxID_ANY, wxString::FromUTF8("\xe2\x9c\x95"), wxDefaultPosition, wxDefaultSize,
                               wxBU_EXACTFIT);
    close->SetToolTip(_("Close this note"));

    auto* sizer = new wxBoxSizer(wxHORIZONTAL);
    sizer->Add(label_, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, FromDIP(6));
    sizer->Add(show, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    sizer->Add(close, 0, wxALIGN_CENTER_VERTICAL);
    SetSizer(sizer);

    show->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { showNext(); });
    close->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { clear(); });
    Hide();
}

void LateStrip::add(uint64_t id, const std::string& from)
{
    late_.emplace_back(id, from);
    update();
}

void LateStrip::clear()
{
    late_.clear();
    update();
}

void LateStrip::showNext()
{
    while (!late_.empty())
    {
        const uint64_t id = late_.front().first;
        late_.erase(late_.begin());
        if (onShow_ && onShow_(id)) break;
    }
    update();
}

void LateStrip::update()
{
    if (late_.size() == 1)
        label_->SetLabel(wxString::Format(_("Late message from %s, higher up"),
                                          wxString::FromUTF8(late_.front().second)));
    else if (!late_.empty())
        label_->SetLabel(wxString::Format(
            wxPLURAL("%d late message, higher up", "%d late messages, higher up", (unsigned)late_.size()),
            (int)late_.size()));
    if (IsShown() == late_.empty())
    {
        Show(!late_.empty());
        GetParent()->Layout();
    }
    Layout();
}
