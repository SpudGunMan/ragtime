#include "SendEditor.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/datetime.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/utils.h>

#include "Html.h"
#include "Language.h"
#include "PicturePreview.h"
#include "PictureView.h"
#include "Pictures.h"
#include "Prefs.h"
#include "SendMaker.h"
#include "ragtime/files/FileRows.h"
#include "ragtime/gearbox/Gearbox.h"

namespace picture = ragtime::picture;
using picture::Send;

namespace
{

wxString utf8(const std::string& text)
{
    return wxString::FromUTF8(text);
}

std::string text(const wxTextCtrl* field)
{
    return std::string(field->GetValue().utf8_str());
}

// The preview's room: the window fits a 1366 × 768 screen.
const wxSize PREVIEW_DIP(400, 200);

} // namespace

SendEditor::SendEditor(wxWindow* parent, const SendEditorContext& context, const std::string& path)
    : wxDialog(parent, wxID_ANY, _("New Send"), wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , context_(context)
    , timer_(this)
{
    build(false);
    // The gear and codec the last Send was made with.
    const std::string mode = loadString(keys::SEND_MODE, "");
    for (size_t i = 0; i < context_.gears.size(); i++)
    {
        if (!mode.empty() && context_.gears[i].mode.name == mode)
        {
            gears_->SetSelection((int)i);
            break;
        }
    }
    codec_->SetSelection(loadInt(keys::SEND_CODEC, 1) == 0 ? 0 : 1);
    if (path.empty() ? pick() : load(path))
    {
        name_->SetValue(wxFileName(utf8(path_)).GetName());
        refresh();
    }
}

SendEditor::SendEditor(wxWindow* parent, const SendEditorContext& context, const Send& send, const wxImage& base,
                       const wxImage& made)
    : wxDialog(parent, wxID_ANY, _("Edit Send"), wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , context_(context)
    , send_(send)
    , was_(send)
    , editing_(true)
    , timer_(this)
{
    build(true);
    name_->SetValue(utf8(send.name));
    side_->SetValue(send.side > 0 ? send.side : picture::DEFAULT_MAX_SIDE);
    if (send.seconds > 0) seconds_->SetValue(send.seconds);
    for (size_t i = 0; i < context_.gears.size(); i++)
    {
        if (!send.mode.empty() && context_.gears[i].mode.name == send.mode)
        {
            gears_->SetSelection((int)i);
            break;
        }
    }
    codec_->SetSelection(send.codec == Send::Codec::CoolChic ? 1 : 0);
    text_->SetValue(utf8(send.text));
    caption_->SetValue(utf8(send.caption));
    // The picture picked, if it is still there; else what the Send kept.
    if (send.source.empty() || !wxFileName::FileExists(utf8(send.source)) || !load(send.source))
    {
        const wxImage& from = base.IsOk() ? base : made;
        if (from.IsOk())
        {
            picked_ = fromWxImage(from);
            path_ = send.source;
            textFixed_ = !base.IsOk();
            file_->SetLabel(wxString::Format(wxString::FromUTF8("%s, %d \xc3\x97 %d"),
                                             _("As kept"), picked_.width, picked_.height));
        }
        if (textFixed_)
        {
            text_->Enable(false);
            text_->SetToolTip(_("This Send was kept from a picture already sent, so its text is part of it"));
        }
    }
    refresh();
}

void SendEditor::build(bool editing)
{
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    view_ = new PictureView(this, FromDIP(PREVIEW_DIP), false);
    view_->setNote(_("Reading the picture..."));
    sizer->Add(view_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);

    auto* grid = new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
    grid->AddGrowableCol(1, 1);
    auto label = [this, grid](const wxString& words) {
        grid->Add(new wxStaticText(this, wxID_ANY, words), 0, wxALIGN_CENTER_VERTICAL);
    };
    auto withUnit = [this](wxWindow* field, const wxString& unit) {
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(field, 0, wxALIGN_CENTER_VERTICAL);
        row->Add(new wxStaticText(this, wxID_ANY, unit), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(6));
        return row;
    };

    label(_("Name:"));
    name_ = new wxTextCtrl(this, wxID_ANY);
    name_->SetToolTip(_("What the Send is called in the menus, and the file's name on the air"));
    grid->Add(name_, 1, wxEXPAND);

    label(_("Picture:"));
    auto* fileRow = new wxBoxSizer(wxHORIZONTAL);
    file_ = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_MIDDLE);
    fileRow->Add(file_, 1, wxALIGN_CENTER_VERTICAL);
    open_ = new wxButton(this, wxID_ANY, _("Open..."));
    open_->SetToolTip(_("Pick another picture"));
    fileRow->Add(open_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
    grid->Add(fileRow, 1, wxEXPAND);

    label(_("Longest side:"));
    side_ = new wxSpinCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, picture::MIN_SIDE,
                           picture::MAX_SIDE, loadInt(keys::PICTURE_SIDE, picture::DEFAULT_MAX_SIDE));
    side_->SetToolTip(_("The most pixels across or down, whichever is longer; a smaller picture keeps its own size"));
    grid->Add(withUnit(side_, _("pixels")), 0, wxALIGN_CENTER_VERTICAL);

    label(_("Made for:"));
    auto* timeRow = new wxBoxSizer(wxHORIZONTAL);
    seconds_ = new wxSpinCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS,
                              picture::MIN_SECONDS, picture::MAX_SECONDS,
                              loadInt(keys::PICTURE_SECONDS, picture::DEFAULT_SECONDS));
    seconds_->SetToolTip(_("The most airtime you would give it. It is made once for this; in a slower gear, or "
                         "with less time allowed, it is cut short to fit as it goes, a little softer"));
    timeRow->Add(seconds_, 0, wxALIGN_CENTER_VERTICAL);
    timeRow->Add(new wxStaticText(this, wxID_ANY, _("seconds in")), 0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT,
                 FromDIP(6));
    gears_ = new wxChoice(this, wxID_ANY);
    for (const PictureGear& g : context_.gears) gears_->Append(utf8(g.label));
    if (!context_.gears.empty()) gears_->SetSelection(0);
    gears_->SetToolTip(_("The gear it is made for: pick the fastest you send pictures in"));
    timeRow->Add(gears_, 1, wxALIGN_CENTER_VERTICAL);
    grid->Add(timeRow, 1, wxEXPAND);

    label(_("Codec:"));
    codec_ = new wxChoice(this, wxID_ANY);
    codec_->Append(_("JPEG 2000 (made at once)"));
    codec_->Append(_("Cool-chic (sharper, takes minutes)"));
    // Cool-chic is what a Send is for: its minutes pass in the background.
    codec_->SetSelection(1);
    codec_->SetToolTip(_("How the picture is coded. Cool-chic is about 2 dB sharper for the bytes but takes this "
                       "computer minutes; as a Send it is made in the background, once"));
    grid->Add(codec_, 0, wxALIGN_CENTER_VERTICAL);

    label(_("Text on it:"));
    text_ = new wxTextCtrl(this, wxID_ANY);
    text_->SetHint(wxString::FromUTF8("{mycall} \xc2\xb7 {grid}"));
    text_->SetToolTip(_("Painted along the bottom of the picture when it is made: {mycall}, {grid} and {date} "
                      "are filled in then. Leave it empty for none"));
    grid->Add(text_, 1, wxEXPAND);

    label(_("Caption:"));
    caption_ = new wxTextCtrl(this, wxID_ANY);
    caption_->SetHint("{theircall} de {mycall} {snr} dB");
    caption_->SetToolTip(_("A line of chat sent with the picture, filled in each time it goes: {theircall}, "
                         "{mycall}, {grid}, {snr}, {utc}, {band} and {date}. You can change it before it goes"));
    grid->Add(caption_, 1, wxEXPAND);
    sizer->Add(grid, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);

    auto* note = new wxStaticText(this, wxID_ANY,
                                  _("What changes with each contact goes in the caption, so the picture is made "
                                    "only once."));
    note->SetForegroundColour(secondaryText());
    sizer->Add(note, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);
    sum_ = new wxStaticText(this, wxID_ANY, "");
    sizer->AddSpacer(4);
    sizer->Add(sum_, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    buttons->Add(new wxButton(this, wxID_CANCEL, _("Cancel")), 0);
    ok_ = new wxButton(this, wxID_OK, editing ? _("Save") : _("Add to Sends"));
    ok_->SetDefault();
    buttons->Add(ok_, 0, wxLEFT, 8);
    sizer->Add(buttons, 0, wxEXPAND | wxALL, 12);
    SetSizerAndFit(sizer);
    SetMinSize(GetSize());
    CentreOnParent();

    open_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (pick()) refresh();
    });
    for (wxSpinCtrl* spin : {side_, seconds_})
    {
        spin->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) { later(); });
        spin->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { later(); });
    }
    gears_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { later(); });
    codec_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { later(); });
    text_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { later(); });
    name_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { later(); });
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); }, timer_.GetId());
    ok_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (accept()) EndModal(wxID_OK);
    });
}

bool SendEditor::pick()
{
    wxFileDialog dialog(this, _("Pick a picture"),
                        path_.empty() ? utf8(loadString(keys::PICTURE_FOLDER, "")) : wxFileName(utf8(path_)).GetPath(),
                        "", pictureWildcard(), wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    PicturePreview preview(dialog);
    if (dialog.ShowModal() != wxID_OK) return false;
    saveString(keys::PICTURE_FOLDER, std::string(dialog.GetDirectory().utf8_str()));
    const bool named = !name_->GetValue().empty();
    if (!load(std::string(dialog.GetPath().utf8_str()))) return false;
    if (!named) name_->SetValue(wxFileName(utf8(path_)).GetName());
    return true;
}

bool SendEditor::load(const std::string& path)
{
    picture::Image image;
    std::string error;
    {
        wxBusyCursor busy;
        if (!loadPicture(path, image, error))
        {
            wxMessageBox(wxFileName(utf8(path)).GetFullName() + wxString::FromUTF8(colon()) + utf8(error), GetTitle(),
                         wxOK | wxICON_INFORMATION, this);
            return false;
        }
    }
    path_ = path;
    picked_ = std::move(image);
    textFixed_ = false;
    text_->Enable(true);
    shrunk_ = picture::Image();
    shrunkSide_ = 0;
    file_->SetLabel(wxString::Format(wxString::FromUTF8("%s, %d \xc3\x97 %d"), wxFileName(utf8(path)).GetFullName(),
                                     picked_.width, picked_.height));
    file_->SetToolTip(utf8(path));
    return true;
}

void SendEditor::later()
{
    timer_.StartOnce(300);
}

const PictureGear* SendEditor::gear() const
{
    int n = gears_->GetSelection();
    if (n < 0 || n >= (int)context_.gears.size()) return nullptr;
    return &context_.gears[(size_t)n];
}

uint64_t SendEditor::budget() const
{
    const PictureGear* g = gear();
    if (g == nullptr || !g->mode.valid()) return 0;
    const Send::Codec codec = codec_->GetSelection() == 1 ? Send::Codec::CoolChic : Send::Codec::Jpeg2000;
    std::string name = text(name_);
    if (name.empty()) name = "picture";
    return picture::broadcastBytesFor(seconds_->GetValue(), picture::sendFileName(name, codec), context_.callsign,
                                      g->mode);
}

std::string SendEditor::filledText() const
{
    picture::CaptionFields fields;
    fields.mycall = context_.callsign;
    fields.grid = context_.locator;
    fields.date = std::string(wxDateTime::Now().ToUTC().Format("%Y-%m-%d").utf8_str());
    return picture::fillCaption(text(text_), fields);
}

wxImage SendEditor::paint() const
{
    wxImage image = toWxImage(shrunk_);
    return textFixed_ ? image : withSendText(image, utf8(filledText()));
}

void SendEditor::refresh()
{
    if (picked_.empty())
    {
        ok_->Enable(false);
        return;
    }
    wxBusyCursor busy;
    const int side = std::max(picture::MIN_SIDE, std::min(picture::MAX_SIDE, side_->GetValue()));
    if (shrunk_.empty() || shrunkSide_ != side)
    {
        int w = 0, h = 0;
        picture::fitWithin(picked_.width, picked_.height, side, w, h);
        shrunk_ = (w == picked_.width && h == picked_.height) ? picked_ : picture::downscale(picked_, w, h);
        shrunkSide_ = side;
    }
    view_->setImage(paint(), false);
    const uint64_t most = budget();
    const PictureGear* g = gear();
    const wxString gearWords = g == nullptr || g->words.empty() ? wxString(_("this gear")) : utf8(g->words);
    wxString sum = wxString::Format(wxString::FromUTF8("%d \xc3\x97 %d. "), shrunk_.width, shrunk_.height);
    if (most == 0)
    {
        sum += wxString::Format(_("Too slow: in %s not even a small picture fits in %s."), gearWords,
                                utf8(ragtime::gearbox::formatDuration(seconds_->GetValue())));
        sum_->SetForegroundColour(badText());
    }
    else
    {
        sum += wxString::Format(_("At most %s for %s in %s."),
                                utf8(subst(trn("{0} byte", "{0} bytes", (unsigned long)most),
                                           {ragtime::files::groupedNumber(most)})),
                                utf8(ragtime::gearbox::formatDuration(seconds_->GetValue())), gearWords);
        sum += " ";
        sum += codec_->GetSelection() == 1 ? _("Cool-chic takes this computer a few minutes: it is made in the "
                                              "background, and is ready in the picture button's menu.")
                                           : _("JPEG 2000 is made in a moment.");
        sum_->SetForegroundColour(GetForegroundColour());
    }
    sum_->SetLabel(sum);
    sum_->Wrap(view_->GetSize().x);
    ok_->Enable(most > 0 && !name_->GetValue().Strip(wxString::both).empty());
    Layout();
    const wxSize room = GetSizer()->GetMinSize();
    const wxSize has = GetClientSize();
    if (room.y > has.y) SetClientSize(has.x, room.y);
}

bool SendEditor::accept()
{
    timer_.Stop();
    refresh();
    std::string name = text(name_);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    while (!name.empty() && name.front() == ' ') name.erase(0, 1);
    const uint64_t most = budget();
    const PictureGear* g = gear();
    if (name.empty() || most == 0 || g == nullptr || picked_.empty()) return false;

    Send next = send_;
    next.name = name;
    next.codec = codec_->GetSelection() == 1 ? Send::Codec::CoolChic : Send::Codec::Jpeg2000;
    next.side = shrunkSide_;
    next.seconds = seconds_->GetValue();
    next.mode = g->mode.name;
    next.gear = g->words;
    next.budget = most;
    next.text = text(text_);
    next.caption = text(caption_);
    next.source = path_;
    // The stream's name follows the Send's, but only a Send made again
    // takes a new one: one made keeps its file.
    const std::string file = picture::sendFileName(name, next.codec);

    remake_ = !editing_ || next.codec != was_.codec || next.side != was_.side || next.seconds != was_.seconds
              || next.mode != was_.mode || next.text != was_.text || next.source != was_.source
              || was_.state == Send::State::Failed;
    if (remake_)
    {
        next.file = file;
        painted_ = paint();
        base_ = toWxImage(shrunk_);
        if (textFixed_) base_ = wxImage();
        saveInt(keys::PICTURE_SIDE, side_->GetValue());
        saveInt(keys::PICTURE_SECONDS, seconds_->GetValue());
        saveString(keys::SEND_MODE, g->mode.name);
        saveInt(keys::SEND_CODEC, codec_->GetSelection());
    }
    send_ = next;
    return true;
}
