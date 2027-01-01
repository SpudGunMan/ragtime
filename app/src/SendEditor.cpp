#include "SendEditor.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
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

#include "ComposerView.h"
#include "CropDialog.h"
#include "Html.h"
#include "ItemBar.h"
#include "Language.h"
#include "OverlayLetters.h"
#include "PicturePreview.h"
#include "Pictures.h"
#include "Prefs.h"
#include "ragtime/files/FileRows.h"
#include "ragtime/gearbox/Gearbox.h"

namespace overlay = ragtime::overlay;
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

// The picture's room: the window fits a 1366 × 768 screen.
const wxSize PICTURE_DIP(520, 340);

// A picture laid on another is kept in memory no bigger than this.
constexpr int INSET_SIDE = 1600;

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
    , made_(made)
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
    caption_->SetValue(utf8(send.caption));
    crop_ = send.crop;
    overlay::Layout layout = send.layout;
    std::string line = layout.empty() ? send.text : std::string();
    // The picture picked, if it is still there; else what the Send kept.
    if (send.source.empty() || !wxFileName::FileExists(utf8(send.source)) || !load(send.source))
    {
        const wxImage& from = base.IsOk() ? base : made;
        if (from.IsOk())
        {
            setPicked(fromWxImage(from), send.source, _("As kept"));
            // Cropped already, and made has its text in it.
            kept_ = true;
            if (!base.IsOk())
            {
                layout = overlay::Layout();
                line.clear();
            }
        }
    }
    else
        crop_ = send.crop;
    showFile();
    if (!picked_.empty())
    {
        shrink();
        view_->composer().setLayout(line.empty() ? layout : lineAlong(line));
        view_->changed();
    }
    // As it is now is as it was: only a change makes it again.
    was_.layout = view_->composer().layout();
    refresh();
}

void SendEditor::build(bool editing)
{
    painter_ = std::make_shared<overlay::Painter>(systemLetters(),
                                                  [this](const std::string& source) { return inset(source); });
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    auto* columns = new wxBoxSizer(wxHORIZONTAL);
    sizer->Add(columns, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);

    // The picture and what is put on it, on the left.
    auto* left = new wxBoxSizer(wxVERTICAL);
    columns->Add(left, 1, wxEXPAND);
    view_ = new ComposerView(this, FromDIP(PICTURE_DIP), painter_);
    view_->setNote(_("Reading the picture..."));
    left->Add(view_, 1, wxEXPAND);
    ItemBar::Host host;
    host.pickPicture = [this]() {
        return askPicture(_("Pick a picture to put on it"), loadString(keys::PICTURE_FOLDER, ""));
    };
    host.haveReceived = [this]() { return !context_.lastReceived.empty(); };
    host.templates = context_.templates;
    items_ = new ItemBar(this, *view_, std::move(host));
    left->Add(items_, 0, wxEXPAND);
    view_->composer().setFields(
        {{"mycall", context_.callsign},
         {"grid", context_.locator},
         {"date", std::string(wxDateTime::Now().ToUTC().Format("%Y-%m-%d").utf8_str())}});
    view_->onPick = [this]() { items_->refresh(); };
    view_->onChange = [this]() { later(); };
    view_->onMenu = [this]() { items_->itemMenu(); };
    view_->onOpen = [this]() { items_->editText(); };

    // What it is and how it goes, on the right.
    right_ = new wxBoxSizer(wxVERTICAL);
    columns->Add(right_, 0, wxEXPAND | wxLEFT, FromDIP(16));

    auto* grid = new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
    grid->AddGrowableCol(1, 1);
    auto label = [this, grid](const wxString& words) {
        grid->Add(new wxStaticText(this, wxID_ANY, words), 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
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
    // Room for a short name: a long one is cut in its middle.
    file_->SetMinSize(FromDIP(wxSize(175, -1)));
    fileRow->Add(file_, 1, wxALIGN_CENTER_VERTICAL);
    open_ = new wxButton(this, wxID_ANY, _("Open..."));
    open_->SetToolTip(_("Pick another picture"));
    fileRow->Add(open_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
    cropButton_ = new wxButton(this, wxID_ANY, _("Crop..."));
    cropButton_->SetToolTip(_("Pick the part of the picture that goes"));
    fileRow->Add(cropButton_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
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
    grid->Add(timeRow, 1, wxEXPAND);
    // On a line of its own, and never so long that the window is: a gear's
    // label can say which station it was heard from.
    grid->AddSpacer(0);
    gears_->SetMinSize(FromDIP(wxSize(200, -1)));
    grid->Add(gears_, 1, wxEXPAND);

    label(_("Codec:"));
    codec_ = new wxChoice(this, wxID_ANY);
    codec_->Append(_("JPEG 2000 (made at once)"));
    codec_->Append(_("Cool-chic (sharper, takes minutes)"));
    // Cool-chic is what a Send is for: its minutes pass in the background.
    codec_->SetSelection(1);
    codec_->SetToolTip(_("How the picture is coded. Cool-chic is about 2 dB sharper for the bytes but takes this "
                       "computer minutes; as a Send it is made in the background, once"));
    grid->Add(codec_, 0, wxALIGN_CENTER_VERTICAL);

    label(_("Caption:"));
    caption_ = new wxTextCtrl(this, wxID_ANY);
    caption_->SetHint("{theircall} de {mycall} {snr} dB");
    caption_->SetToolTip(_("A line of chat sent with the picture, filled in each time it goes: {theircall}, "
                         "{mycall}, {grid}, {snr}, {utc}, {band} and {date}. You can change it before it goes"));
    grid->Add(caption_, 1, wxEXPAND);
    right_->Add(grid, 0, wxEXPAND);

    note_ = new wxStaticText(this, wxID_ANY, "");
    right_->Add(note_, 0, wxEXPAND | wxTOP, 12);
    sum_ = new wxStaticText(this, wxID_ANY, "");
    right_->AddSpacer(8);
    right_->Add(sum_, 0, wxEXPAND);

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
    cropButton_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { cropIt(); });
    for (wxSpinCtrl* spin : {side_, seconds_})
    {
        spin->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) { later(); });
        spin->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { later(); });
    }
    gears_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { later(); });
    codec_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { later(); });
    name_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { later(); });
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); }, timer_.GetId());
    ok_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (accept()) EndModal(wxID_OK);
    });
}

std::string SendEditor::askPicture(const wxString& title, const std::string& folder)
{
    wxFileDialog dialog(this, title, utf8(folder), "", pictureWildcard(), PICK_PICTURE_STYLE);
    PicturePreview preview(dialog);
    if (dialog.ShowModal() != wxID_OK) return std::string();
    saveString(keys::PICTURE_FOLDER, std::string(dialog.GetDirectory().utf8_str()));
    return std::string(dialog.GetPath().utf8_str());
}

bool SendEditor::pick()
{
    const std::string path = askPicture(
        _("Pick a picture"), path_.empty() ? loadString(keys::PICTURE_FOLDER, "")
                                           : std::string(wxFileName(utf8(path_)).GetPath().utf8_str()));
    if (path.empty()) return false;
    const bool named = !name_->GetValue().empty();
    if (!load(path)) return false;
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
    setPicked(std::move(image), path, wxFileName(utf8(path)).GetFullName());
    return true;
}

void SendEditor::setPicked(picture::Image image, const std::string& path, const wxString& label)
{
    path_ = path;
    picked_ = std::move(image);
    // What is on it stays; the crop was of the other one.
    crop_ = picture::Part();
    kept_ = false;
    shrunk_ = picture::Image();
    fileLabel_ = label;
    showFile();
}

void SendEditor::showFile()
{
    wxString words = fileLabel_;
    if (!picked_.empty())
    {
        const picture::Rect part = picture::partOf(crop_, picked_.width, picked_.height);
        words += wxString::Format(wxString::FromUTF8(", %d \xc3\x97 %d"), part.width, part.height);
        if (!crop_.whole()) words += ", " + _("cropped");
    }
    file_->SetLabel(words);
    file_->SetToolTip(path_.empty() ? words : words + "\n" + utf8(path_));
}

void SendEditor::cropIt()
{
    if (picked_.empty()) return;
    CropDialog dialog(this, picked_, crop_);
    if (dialog.ShowModal() != wxID_OK || dialog.part() == crop_) return;
    crop_ = dialog.part();
    showFile();
    refresh();
}

std::shared_ptr<const picture::Image> SendEditor::inset(const std::string& source)
{
    const std::string path = source == overlay::LAST_RECEIVED ? context_.lastReceived : source;
    if (path.empty()) return nullptr;
    auto found = insets_.find(path);
    if (found != insets_.end()) return found->second;
    auto image = std::make_shared<picture::Image>();
    std::string error;
    // One received may be Cool-chic, which only Ragtime reads.
    if (isAirPicture(path) ? !decodePictureFile(path, *image, error) : !loadPicture(path, *image, error))
        return insets_[path] = nullptr;
    int w = 0, h = 0;
    picture::fitWithin(image->width, image->height, INSET_SIDE, w, h);
    if (w != image->width) *image = picture::downscale(*image, w, h);
    return insets_[path] = image;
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

void SendEditor::shrink()
{
    const int side = std::max(picture::MIN_SIDE, std::min(picture::MAX_SIDE, side_->GetValue()));
    if (picked_.empty() || (!shrunk_.empty() && shrunkSide_ == side && shrunkCrop_ == crop_)) return;
    wxBusyCursor busy;
    picture::Image part;
    if (!crop_.whole()) part = picture::crop(picked_, picture::partOf(crop_, picked_.width, picked_.height));
    const picture::Image& from = crop_.whole() ? picked_ : part;
    int w = 0, h = 0;
    picture::fitWithin(from.width, from.height, side, w, h);
    shrunk_ = (w == from.width && h == from.height) ? from : picture::downscale(from, w, h);
    shrunkSide_ = side;
    shrunkCrop_ = crop_;
    view_->setBase(shrunk_);
}

overlay::Layout SendEditor::lineAlong(const std::string& text)
{
    overlay::TextItem item;
    item.text = text;
    item.x = 0.5;
    item.y = 0.97;
    item.anchor = "mb";
    item.align = "center";
    item.bold = true;
    item.size = std::max(9.0, std::min(shrunk_.width, shrunk_.height) / 14.0) / shrunk_.height;
    // Too long for the width: smaller until it fits.
    overlay::TextItem filled = item;
    filled.text = overlay::fill(text, view_->composer().fields());
    const double wide = painter_->box(filled, shrunk_.width, shrunk_.height).width;
    const double room = shrunk_.width * 0.92;
    if (wide > room) item.size *= room / wide;
    overlay::Layout layout;
    layout.items.push_back(item);
    return layout;
}

void SendEditor::refresh()
{
    cropButton_->Enable(!picked_.empty());
    if (picked_.empty())
    {
        ok_->Enable(false);
        return;
    }
    shrink();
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
    const int column = right_->GetSize().x;
    sum_->Wrap(column);

    // What changes with each contact doesn't belong on the picture.
    wxString note = _("What changes with each contact goes in the caption, so the picture is made only once.");
    bool wrong = false;
    const std::vector<std::string> contact = overlay::contactFields(view_->composer().layout());
    if (!contact.empty())
    {
        wxString names;
        for (const std::string& name : contact) names += (names.empty() ? "" : ", ") + utf8(name);
        note = wxString::Format(_("%s changes with each contact, so it can't go on the picture: put it in the caption."),
                                names);
        wrong = true;
    }
    else
    {
        for (const overlay::Item& item : view_->composer().layout().items)
        {
            const overlay::ImageItem* image = std::get_if<overlay::ImageItem>(&item);
            if (image == nullptr || painter_->pictureOf(*image)) continue;
            note = image->source == overlay::LAST_RECEIVED
                       ? wxString(_("No picture has been received yet, so its place stays empty."))
                       : wxString::Format(_("%s can't be read, so its place stays empty."),
                                          wxFileName(utf8(image->source)).GetFullName());
            wrong = true;
        }
    }
    note_->SetForegroundColour(wrong ? quietText() : secondaryText());
    note_->SetLabel(note);
    note_->Wrap(column);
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
    next.source = path_;
    next.layout = view_->composer().layout();
    next.text = overlay::words(next.layout);
    next.crop = crop_;
    if (kept_)
    {
        // The Send's own picture, cropped as it was; cropped further, it is
        // no longer a part of the one picked.
        if (crop_.whole()) next.crop = was_.crop;
        else
        {
            next.crop = picture::Part();
            next.source.clear();
        }
    }
    next.caption = text(caption_);
    // The stream's name follows the Send's, but only a Send made again
    // takes a new one: one made keeps its file.
    const std::string file = picture::sendFileName(name, next.codec);

    painted_ = toWxImage(view_->painted());
    // The picture last received may be another by now.
    const bool another = next.layout.usesLastReceived()
                         && (!made_.IsOk() || made_.GetSize() != painted_.GetSize()
                             || std::memcmp(painted_.GetData(), made_.GetData(),
                                            (size_t)painted_.GetWidth() * painted_.GetHeight() * 3)
                                    != 0);
    remake_ = !editing_ || another || next.codec != was_.codec || next.side != was_.side || next.seconds != was_.seconds
              || next.mode != was_.mode || next.source != was_.source || !(next.crop == was_.crop)
              || overlay::write(next.layout) != overlay::write(was_.layout)
              || was_.state == Send::State::Failed;
    if (remake_)
    {
        next.file = file;
        base_ = toWxImage(shrunk_);
        saveInt(keys::PICTURE_SIDE, side_->GetValue());
        saveInt(keys::PICTURE_SECONDS, seconds_->GetValue());
        saveString(keys::SEND_MODE, g->mode.name);
        saveInt(keys::SEND_CODEC, codec_->GetSelection());
    }
    else
        painted_ = wxImage();
    send_ = next;
    return true;
}
