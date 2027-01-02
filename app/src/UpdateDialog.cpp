#include "UpdateDialog.h"

#include <utility>

#include <wx/button.h>
#include <wx/intl.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/utils.h>

using ragtime::update::Offer;

namespace
{

struct Words
{
    wxString title;
    wxString detail;
    wxString get;
    wxString skip;
};

Words wordsFor(const Offer& offer)
{
    const wxString yours = wxString::FromUTF8(offer.yours);
    const wxString theirs = wxString::FromUTF8(offer.theirs);
    Words w;
    w.skip = _("Skip this version");
    switch (offer.kind)
    {
        case Offer::Kind::Release:
            w.title = wxString::Format(_("Ragtime %s is out"), theirs);
            w.detail = wxString::Format(_("You have %s."), yours);
            if (offer.download.empty())
                w.get = _("Open its page");
            else
            {
                w.detail += " " + _("Click \"Download\" to launch your web browser to obtain the latest release. "
                                    "Afterwards, quit Ragtime, then put the new one in the old one's place: your "
                                    "settings and logs stay.");
                w.get = _("Download");
            }
            break;
        case Offer::Kind::Main:
            w.title = wxString::Format(wxPLURAL("Ragtime's main has %d newer commit", "Ragtime's main has %d newer commits",
                                                offer.commits),
                                       offer.commits);
            w.detail = wxString::Format(_("This copy was built from %s. Pull main and build it again to have them."),
                                        yours);
            w.get = _("See the commits");
            w.skip = _("Skip these");
            break;
        case Offer::Kind::Data2G:
            w.title = wxString::Format(_("Data2G %s is out"), theirs);
            w.detail = wxString::Format(_("Your data2g-host says it is %s. One run from its source may say an older "
                                          "version than it is."),
                                        yours);
            w.get = _("Open its page");
            break;
    }
    return w;
}

} // namespace

UpdateDialog::UpdateDialog(wxWindow* parent, const std::vector<Offer>& offers, std::function<void(const Offer&)> skip)
    : wxDialog(parent, wxID_ANY, _("Updates"))
    , left_((int)offers.size())
{
    // Made first, so the keys start on it if the window does get them, and
    // never given them here: on Windows that would bring the window up.
    auto* later = new wxButton(this, wxID_CANCEL, _("Later"));
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    for (const Offer& offer : offers)
    {
        const Words words = wordsFor(offer);
        auto* title = new wxStaticText(this, wxID_ANY, words.title);
        title->SetFont(title->GetFont().Bold().Larger());
        auto* detail = new wxStaticText(this, wxID_ANY, words.detail);
        detail->Wrap(FromDIP(420));
        // A little over what it measures: Windows can clip the last letter.
        detail->SetMinSize(detail->GetBestSize() + wxSize(FromDIP(6), 0));
        auto* get = new wxButton(this, wxID_ANY, words.get);
        get->SetToolTip(wxString::FromUTF8(offer.download.empty() ? offer.page : offer.file));
        auto* no = new wxButton(this, wxID_ANY, words.skip);
        auto* buttons = new wxBoxSizer(wxHORIZONTAL);
        buttons->Add(get, 0, wxRIGHT, 6);
        if (!offer.download.empty())
        {
            auto* news = new wxButton(this, wxID_ANY, _("What's new"));
            news->SetToolTip(wxString::FromUTF8(offer.page));
            news->Bind(wxEVT_BUTTON, [page = offer.page](wxCommandEvent&) {
                wxLaunchDefaultBrowser(wxString::FromUTF8(page));
            });
            buttons->Add(news, 0, wxRIGHT, 6);
        }
        buttons->Add(no);
        get->Bind(wxEVT_BUTTON, [this, get, no, url = offer.download.empty() ? offer.page : offer.download](
                                    wxCommandEvent&) {
            if (wxLaunchDefaultBrowser(wxString::FromUTF8(url))) done(get, no);
        });
        no->Bind(wxEVT_BUTTON, [this, get, no, skip, offer](wxCommandEvent&) {
            skip(offer);
            done(get, no);
        });

        if (&offer != &offers.front()) sizer->Add(new wxStaticLine(this), 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);
        sizer->Add(title, 0, wxLEFT | wxRIGHT | wxTOP, 12);
        sizer->Add(detail, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);
        sizer->Add(buttons, 0, wxLEFT | wxRIGHT | wxTOP, 12);
    }
    sizer->Add(later, 0, wxALIGN_RIGHT | wxALL, 12);
    SetSizerAndFit(sizer);
    CentreOnParent();
    SetEscapeId(wxID_CANCEL);
    later->SetDefault();
    later->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Close(); });
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) { Destroy(); });
}

// One offer answered: the window goes with the last.
void UpdateDialog::done(wxWindow* get, wxWindow* skip)
{
    get->Disable();
    skip->Disable();
    if (--left_ <= 0) Close();
}
