#include "SendsFrame.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dcbuffer.h>
#include <wx/filename.h>
#include <wx/gauge.h>
#include <wx/graphics.h>
#include <wx/listbox.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/scrolwin.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/srchctrl.h>
#include <wx/stattext.h>
#include <wx/tglbtn.h>

#include "Html.h"
#include "Language.h"
#include "PictureView.h"
#include "SendMaker.h"
#include "Theme.h"
#include "ragtime/files/FileRows.h"
#include "ragtime/gearbox/Gearbox.h"
#include "ragtime/radio/PathLog.h"

namespace picture = ragtime::picture;
using picture::Send;

namespace
{

wxString utf8(const std::string& text)
{
    return wxString::FromUTF8(text);
}

std::string bytesText(uint64_t bytes)
{
    return subst(trn("{0} byte", "{0} bytes", (unsigned long)bytes), {ragtime::files::groupedNumber(bytes)});
}

wxString whenText(uint64_t ms)
{
    if (ms == 0) return wxString();
    wxDateTime when((wxLongLong)(long long)ms);
    return when.Format("%Y-%m-%d %H:%M");
}

bool contains(const std::string& text, const std::string& term)
{
    if (term.empty()) return true;
    auto low = [](std::string s) {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        return s;
    };
    return low(text).find(low(term)) != std::string::npos;
}

enum Action
{
    ACT_BROADCAST = 1,
    ACT_SEND_PEER,
    ACT_EDIT,
    ACT_REMAKE,
    ACT_RETRY,
    ACT_DELETE,
    ACT_KEEP,
    ACT_VIEW
};

} // namespace

// One card on a shelf.
struct SendsFrame::Card
{
    std::string key;            // a Send's id, or a sent picture's path
    wxString title;
    wxString detail;
    wxColour detailColour;      // or wxNullColour for the quiet one
    wxImage thumb;
    double progress = -1.0;     // being made: how far
};

// The cards, in rows that fill the width, scrolled down.
class SendCards : public wxScrolledCanvas
{
public:
    explicit SendCards(wxWindow* parent)
        : wxScrolledCanvas(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL | wxBORDER_THEME)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetScrollRate(0, FromDIP(16));
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) { paint(); });
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
            layout();
            e.Skip();
        });
        Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) {
            SetFocus();
            pick(hit(e.GetPosition()));
        });
        Bind(wxEVT_LEFT_DCLICK, [this](wxMouseEvent& e) {
            int n = hit(e.GetPosition());
            if (n >= 0 && onOpen) onOpen(n);
        });
        Bind(wxEVT_CONTEXT_MENU, [this](wxContextMenuEvent& e) {
            wxPoint at = e.GetPosition() == wxDefaultPosition ? wxPoint(0, 0) : ScreenToClient(e.GetPosition());
            int n = e.GetPosition() == wxDefaultPosition ? picked_ : hit(at);
            if (n < 0) return;
            pick(n);
            if (onMenu) onMenu(n);
        });
        Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
            const int across = std::max(1, columns());
            int n = picked_;
            switch (e.GetKeyCode())
            {
                case WXK_LEFT: n = std::max(0, n - 1); break;
                case WXK_RIGHT: n = std::min((int)cards_.size() - 1, n + 1); break;
                case WXK_UP: n = std::max(0, n - across); break;
                case WXK_DOWN: n = std::min((int)cards_.size() - 1, n + across); break;
                case WXK_RETURN:
                case WXK_NUMPAD_ENTER:
                    if (picked_ >= 0 && onOpen) onOpen(picked_);
                    return;
                default: e.Skip(); return;
            }
            if (!cards_.empty()) pick(std::max(0, n));
        });
    }

    void setCards(std::vector<SendsFrame::Card> cards, const std::string& keep, const wxString& empty)
    {
        cards_ = std::move(cards);
        empty_ = empty;
        picked_ = -1;
        for (size_t i = 0; i < cards_.size(); i++)
            if (cards_[i].key == keep) picked_ = (int)i;
        if (picked_ < 0 && !cards_.empty()) picked_ = 0;
        bitmaps_.clear();
        layout();
        Refresh();
    }
    // A card's progress or thumbnail moved, nothing else.
    void update(const std::string& key, double progress, const wxImage& thumb)
    {
        for (size_t i = 0; i < cards_.size(); i++)
        {
            if (cards_[i].key != key) continue;
            cards_[i].progress = progress;
            if (thumb.IsOk())
            {
                cards_[i].thumb = thumb;
                bitmaps_.erase(i);
            }
            RefreshRect(rectOf((int)i), false);
        }
    }
    void setThumb(const std::string& key, const wxImage& thumb)
    {
        for (size_t i = 0; i < cards_.size(); i++)
        {
            if (cards_[i].key != key) continue;
            cards_[i].thumb = thumb;
            bitmaps_.erase(i);
            Refresh();
        }
    }
    int picked() const { return picked_; }
    const SendsFrame::Card* card(int n) const
    {
        return n >= 0 && n < (int)cards_.size() ? &cards_[(size_t)n] : nullptr;
    }
    std::function<void(int)> onPick, onOpen, onMenu;

private:
    wxSize cardSize() const { return FromDIP(wxSize(156, 152)); }
    wxSize thumbSize() const { return FromDIP(wxSize(140, 96)); }
    int gap() const { return FromDIP(10); }
    int columns() const
    {
        const int w = GetClientSize().x - gap();
        return std::max(1, w / (cardSize().x + gap()));
    }
    wxRect rectOf(int n) const
    {
        const int across = columns();
        const int x = gap() + (n % across) * (cardSize().x + gap());
        const int y = gap() + (n / across) * (cardSize().y + gap());
        wxPoint at = CalcScrolledPosition(wxPoint(x, y));
        return wxRect(at, cardSize());
    }
    int hit(const wxPoint& at) const
    {
        for (size_t i = 0; i < cards_.size(); i++)
            if (rectOf((int)i).Contains(at)) return (int)i;
        return -1;
    }
    void layout()
    {
        const int across = columns();
        const int rows = ((int)cards_.size() + across - 1) / across;
        SetVirtualSize(-1, gap() + rows * (cardSize().y + gap()));
    }
    void pick(int n)
    {
        if (n < 0 || n >= (int)cards_.size()) return;
        if (n != picked_)
        {
            picked_ = n;
            Refresh();
            // In sight.
            wxRect r = rectOf(n);
            int unitY = 1;
            GetScrollPixelsPerUnit(nullptr, &unitY);
            if (unitY > 0)
            {
                const wxPoint top = CalcUnscrolledPosition(r.GetTopLeft());
                if (r.GetTop() < 0) Scroll(-1, top.y / unitY);
                else if (r.GetBottom() > GetClientSize().y)
                    Scroll(-1, (top.y + r.GetHeight() - GetClientSize().y) / unitY + 1);
            }
        }
        if (onPick) onPick(n);
    }
    const wxBitmap& bitmapOf(size_t n)
    {
        auto it = bitmaps_.find(n);
        if (it != bitmaps_.end()) return it->second;
        wxBitmap bitmap;
        const wxImage& image = cards_[n].thumb;
        if (image.IsOk())
        {
            const wxSize room = thumbSize();
            const double scale = std::min((double)room.x / image.GetWidth(), (double)room.y / image.GetHeight());
            const int w = std::max(1, (int)std::lround(image.GetWidth() * scale));
            const int h = std::max(1, (int)std::lround(image.GetHeight() * scale));
            bitmap = wxBitmap(image.Scale(w, h, wxIMAGE_QUALITY_HIGH));
        }
        return bitmaps_[n] = bitmap;
    }
    void paint()
    {
        wxAutoBufferedPaintDC dc(this);
        const wxColour back = wxSystemSettings::GetColour(wxSYS_COLOUR_LISTBOX);
        dc.SetBackground(wxBrush(back));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxColour text = wxSystemSettings::GetColour(wxSYS_COLOUR_LISTBOXTEXT);
        if (cards_.empty())
        {
            gc->SetFont(GetFont(), secondaryText());
            double tw = 0, th = 0;
            gc->GetTextExtent(empty_, &tw, &th);
            gc->DrawText(empty_, std::max(0.0, (GetClientSize().x - tw) / 2), FromDIP(40));
            return;
        }
        const wxColour pickedColour = wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT);
        const wxFont bold = GetFont().Bold();
        const wxFont small = GetFont().Smaller();
        for (size_t i = 0; i < cards_.size(); i++)
        {
            wxRect r = rectOf((int)i);
            if (r.GetBottom() < 0 || r.GetTop() > GetClientSize().y) continue;
            const SendsFrame::Card& c = cards_[i];
            const bool picked = (int)i == picked_;
            gc->SetPen(wxPen(picked ? pickedColour : quietSurface(), picked ? FromDIP(2) : 1));
            gc->SetBrush(wxBrush(picked ? quietSurface() : back));
            gc->DrawRoundedRectangle(r.x + 0.5, r.y + 0.5, r.width - 1, r.height - 1, FromDIP(6));
            const wxSize room = thumbSize();
            const int tx = r.x + (r.width - room.x) / 2, ty = r.y + FromDIP(8);
            const wxBitmap& bitmap = bitmapOf(i);
            if (bitmap.IsOk())
                gc->DrawBitmap(bitmap, tx + (room.x - bitmap.GetWidth()) / 2, ty + (room.y - bitmap.GetHeight()) / 2,
                               bitmap.GetWidth(), bitmap.GetHeight());
            if (c.progress >= 0.0)
            {
                // Being made: a bar along the thumbnail's foot.
                const double h = FromDIP(6);
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->SetBrush(wxBrush(wxColour(0, 0, 0, 120)));
                gc->DrawRectangle(tx, ty + room.y - h, room.x, h);
                gc->SetBrush(wxBrush(accentText()));
                gc->DrawRectangle(tx, ty + room.y - h, room.x * std::min(1.0, c.progress), h);
            }
            const double textX = r.x + FromDIP(8), textW = r.width - FromDIP(16);
            auto line = [&](const wxString& words, const wxFont& font, const wxColour& colour, double y) {
                gc->SetFont(font, colour);
                wxString shown = words;
                double tw = 0, th = 0;
                gc->GetTextExtent(shown, &tw, &th);
                while (tw > textW && shown.length() > 1)
                {
                    shown = shown.Left(shown.length() - 2) + wxString::FromUTF8("\xe2\x80\xa6");
                    gc->GetTextExtent(shown, &tw, &th);
                }
                gc->DrawText(shown, textX, y);
            };
            const double y0 = ty + room.y + FromDIP(6);
            line(c.title, bold, text, y0);
            line(c.detail, small, c.detailColour.IsOk() ? c.detailColour : secondaryText(), y0 + FromDIP(18));
        }
    }

    std::vector<SendsFrame::Card> cards_;
    std::map<size_t, wxBitmap> bitmaps_;
    wxString empty_;
    int picked_ = -1;
};

SendsFrame::SendsFrame(wxWindow* parent, SendMaker& maker, SendsHost host, bool onTop)
    : wxFrame(parent, wxID_ANY, _("Sends"), wxDefaultPosition, wxDefaultSize,
              wxDEFAULT_FRAME_STYLE | (onTop ? wxFRAME_FLOAT_ON_PARENT : 0))
    , maker_(maker)
    , host_(std::move(host))
    , readTimer_(this)
{
    auto* panel = new wxPanel(this);
    auto* sizer = new wxBoxSizer(wxVERTICAL);

    auto* top = new wxBoxSizer(wxHORIZONTAL);
    newSend_ = new wxButton(panel, wxID_ANY, _("New Send..."));
    newSend_->SetToolTip(_("Code a picture ahead of time, in the background, so it is ready to go at once"));
    top->Add(newSend_, 0, wxALIGN_CENTER_VERTICAL);
    top->AddStretchSpacer();
    top->Add(new wxStaticText(panel, wxID_ANY, _("Times for:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    times_ = new wxChoice(panel, wxID_ANY);
    times_->SetToolTip(_("How long each picture takes on D2G in this gear, whole or cut short to fit the time it "
                       "was made for"));
    top->Add(times_, 0, wxALIGN_CENTER_VERTICAL);
    search_ = new wxSearchCtrl(panel, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(180, -1)));
    search_->ShowCancelButton(true);
    search_->SetDescriptiveText(_("Search"));
    top->Add(search_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 12);
    sizer->Add(top, 0, wxEXPAND | wxALL, 10);

    auto* body = new wxBoxSizer(wxHORIZONTAL);
    shelves_ = new wxListBox(panel, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(150, -1)));
    shelves_->Append(_("Ready"));
    shelves_->Append(_("Being made"));
    shelves_->Append(_("Sent"));
    shelves_->SetSelection(READY);
    body->Add(shelves_, 0, wxEXPAND | wxRIGHT, 8);
    cards_ = new SendCards(panel);
    cards_->SetMinSize(FromDIP(wxSize(360, 300)));
    body->Add(cards_, 1, wxEXPAND | wxRIGHT, 8);

    auto* side = new wxPanel(panel);
    side_ = side;
    auto* sideSizer = new wxBoxSizer(wxVERTICAL);
    view_ = new PictureView(side, FromDIP(wxSize(280, 170)), false);
    sideSizer->Add(view_, 0, wxEXPAND);
    title_ = new wxStaticText(side, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END);
    title_->SetFont(title_->GetFont().Bold().Larger());
    sideSizer->Add(title_, 0, wxEXPAND | wxTOP, 8);
    details_ = new wxStaticText(side, wxID_ANY, "");
    sideSizer->Add(details_, 0, wxEXPAND | wxTOP, 4);
    actions_ = new wxBoxSizer(wxVERTICAL);
    sideSizer->Add(actions_, 0, wxEXPAND | wxTOP, 10);
    side->SetSizer(sideSizer);
    side->SetMinSize(FromDIP(wxSize(280, -1)));
    body->Add(side, 0, wxEXPAND);
    sizer->Add(body, 1, wxEXPAND | wxLEFT | wxRIGHT, 10);

    auto* bottom = new wxBoxSizer(wxHORIZONTAL);
    making_ = new wxStaticText(panel, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END);
    bottom->Add(making_, 1, wxALIGN_CENTER_VERTICAL);
    gauge_ = new wxGauge(panel, wxID_ANY, 1000, wxDefaultPosition, FromDIP(wxSize(160, -1)));
    bottom->Add(gauge_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
    pause_ = new wxToggleButton(panel, wxID_ANY, _("Pause"));
    pause_->SetToolTip(_("Hold the queue: the Send being made finishes, and the next waits until you press it again"));
    bottom->Add(pause_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
    sizer->Add(bottom, 0, wxEXPAND | wxALL, 10);

    panel->SetSizer(sizer);
    auto* frameSizer = new wxBoxSizer(wxVERTICAL);
    frameSizer->Add(panel, 1, wxEXPAND);
    SetSizer(frameSizer);
    // Fits a 1366 × 768 screen.
    SetSize(FromDIP(wxSize(980, 620)));
    SetMinSize(FromDIP(wxSize(760, 480)));
    CentreOnParent();

    newSend_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (host_.newSend) host_.newSend();
    });
    times_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { fill(); });
    search_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { fill(); });
    shelves_->Bind(wxEVT_LISTBOX, [this](wxCommandEvent&) {
        int n = shelves_->GetSelection();
        if (n < 0) return;
        shelf_ = (Shelf)n;
        if (shelf_ == SENT) readSent();
        fill();
    });
    pause_->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent&) { maker_.setPaused(pause_->GetValue()); });
    cards_->onPick = [this](int) { showDetail(); };
    cards_->onOpen = [this](int) {
        if (shelf_ == READY) act(ACT_BROADCAST);
        else if (shelf_ == SENT) act(ACT_VIEW);
        else act(ACT_EDIT);
    };
    cards_->onMenu = [this](int n) { cardMenu(n); };
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
        bool any = false;
        for (PictureReader::Done& d : reader_.take())
        {
            any = true;
            wxImage thumb = d.ok ? toWxImage(d.image) : wxImage();
            if (thumb.IsOk())
            {
                const int side = std::max(thumb.GetWidth(), thumb.GetHeight());
                if (side > SEND_THUMB_SIDE)
                    thumb = thumb.Scale(std::max(1, thumb.GetWidth() * SEND_THUMB_SIDE / side),
                                        std::max(1, thumb.GetHeight() * SEND_THUMB_SIDE / side), wxIMAGE_QUALITY_HIGH);
            }
            sentThumbs_[d.path] = thumb;
            if (shelf_ == SENT) cards_->setThumb(d.path, thumb);
        }
        if (any && shelf_ == SENT) showDetail();
        if (!reader_.busy()) readTimer_.Stop();
    }, readTimer_.GetId());

    refresh();
}

SendsFrame::~SendsFrame()
{
    readTimer_.Stop();
}

void SendsFrame::show(Shelf shelf, const std::string& key)
{
    shelf_ = shelf;
    shelves_->SetSelection(shelf);
    if (shelf_ == SENT) readSent();
    wantKey_ = key;
    fill();
}

const PictureGear* SendsFrame::timesGear() const
{
    int n = times_->GetSelection();
    if (n < 0 || n >= (int)gears_.size()) return nullptr;
    return &gears_[(size_t)n];
}

std::string SendsFrame::keyPicked() const
{
    const Card* c = cards_->card(cards_->picked());
    return c ? c->key : std::string();
}

void SendsFrame::refresh()
{
    // The gears may have changed (connected, another picked): kept by name.
    const std::string was = timesGear() ? timesGear()->mode.name : std::string();
    gears_ = host_.context ? host_.context().gears : std::vector<PictureGear>();
    times_->Clear();
    int keep = 0;
    for (size_t i = 0; i < gears_.size(); i++)
    {
        times_->Append(utf8(gears_[i].label));
        if (!was.empty() && keep == 0 && gears_[i].mode.name == was) keep = (int)i;
    }
    if (!gears_.empty()) times_->SetSelection(keep);
    times_->Enable(gears_.size() > 1);
    if (shelf_ == SENT) readSent();
    pause_->SetValue(maker_.paused());
    fill();
    progress();
}

void SendsFrame::readSent()
{
    sent_ = picture::sentPictures(host_.sentFolder ? host_.sentFolder() : std::string(), 200);
    for (const picture::SentPicture& s : sent_)
    {
        if (sentThumbs_.count(s.path)) continue;
        reader_.read(s.path);
    }
    if (reader_.busy()) readTimer_.Start(150);
}

void SendsFrame::fill()
{
    const std::string keep = wantKey_.empty() ? keyPicked() : wantKey_;
    wantKey_.clear();
    const std::string term = std::string(search_->GetValue().utf8_str());
    const PictureGear* gear = timesGear();
    const SendEditorContext context = host_.context ? host_.context() : SendEditorContext();
    std::vector<Card> cards;
    int ready = 0, making = 0;
    for (const Send& s : maker_.sends())
    {
        if (s.ready()) ready++;
        else making++;
        const bool onShelf = shelf_ == READY ? s.ready() : shelf_ == MAKING ? !s.ready() : false;
        if (!onShelf || !contains(s.name + " " + s.caption + " " + s.text, term)) continue;
        Card c;
        c.key = s.id;
        c.title = utf8(s.name);
        c.thumb = maker_.thumb(s.id);
        if (s.ready())
        {
            std::vector<uint8_t> stream;
            maker_.stream(s.id, stream);
            if (gear != nullptr)
            {
                SendFit fit = fitSend(stream, s.file, context.callsign, gear->mode, s.seconds, true);
                c.detail = fitWords(fit);
                if (fit.tooSlow()) c.detailColour = badText();
            }
            else
                c.detail = utf8(bytesText(s.bytes));
        }
        else if (s.state == Send::State::Failed)
        {
            c.detail = _("couldn't be made");
            c.detailColour = badText();
        }
        else if (s.id == maker_.making())
        {
            c.progress = maker_.progress();
            c.detail = wxString::Format(_("being made: %d%%"), (int)std::floor(c.progress * 100.0));
            c.detailColour = accentText();
        }
        else
            c.detail = maker_.paused() ? _("waiting (paused)") : _("waiting its turn");
        cards.push_back(std::move(c));
    }
    if (shelf_ == SENT)
    {
        for (const picture::SentPicture& s : sent_)
        {
            if (!contains(s.name, term)) continue;
            Card c;
            c.key = s.path;
            c.title = utf8(s.name);
            auto t = sentThumbs_.find(s.path);
            if (t != sentThumbs_.end()) c.thumb = t->second;
            c.detail = whenText(s.sentMs) + wxString::FromUTF8(" \xc2\xb7 ") + utf8(bytesText(s.bytes));
            cards.push_back(std::move(c));
        }
    }
    shelves_->SetString(READY, wxString::Format(_("Ready (%d)"), ready));
    shelves_->SetString(MAKING, wxString::Format(_("Being made (%d)"), making));
    shelves_->SetString(SENT, sent_.empty() && shelf_ != SENT ? wxString(_("Sent")) : wxString::Format(_("Sent (%d)"), (int)sent_.size()));
    const wxString empty = shelf_ == READY  ? _("No Sends ready yet. New Send... makes one.")
                           : shelf_ == MAKING ? _("Nothing being made.")
                                              : _("No pictures sent yet.");
    cards_->setCards(std::move(cards), keep, empty);
    showDetail();
}

void SendsFrame::progress()
{
    const Send* s = maker_.making().empty() ? nullptr : maker_.find(maker_.making());
    int waiting = 0;
    for (const Send& each : maker_.sends())
        if (each.state == Send::State::Queued) waiting++;
    if (s != nullptr)
    {
        const double done = maker_.progress();
        wxString words = wxString::Format(_("Making %s: %d%%"), utf8(s->name), (int)std::floor(done * 100.0));
        const double elapsed = maker_.elapsedSeconds();
        if (done > 0.03 && elapsed > 5.0)
            words += wxString::Format(_(", about %s left"),
                                      utf8(ragtime::gearbox::formatDuration(elapsed * (1.0 - done) / done)));
        if (waiting > 0) words += wxString::Format(wxPLURAL(", %d more waiting", ", %d more waiting", waiting), waiting);
        making_->SetLabel(words);
        gauge_->SetValue((int)std::lround(std::min(1.0, done) * 1000.0));
        gauge_->Show();
        cards_->update(s->id, done, wxImage());
        if (keyPicked() == s->id)
        {
            wxImage now = maker_.takePreview();
            if (now.IsOk()) view_->setImage(now);
        }
    }
    else
    {
        making_->SetLabel(maker_.paused() && waiting > 0
                              ? wxString::Format(wxPLURAL("Paused: %d Send waiting", "Paused: %d Sends waiting", waiting), waiting)
                              : wxString(_("Nothing being made.")));
        gauge_->SetValue(0);
        gauge_->Hide();
    }
    making_->GetParent()->Layout();
}

void SendsFrame::showDetail()
{
    const Card* c = cards_->card(cards_->picked());
    actions_->Clear(true);
    if (c == nullptr)
    {
        title_->SetLabel("");
        details_->SetLabel("");
        view_->setImage(wxImage());
        view_->setNote(_("Nothing picked"));
        side_->Layout();
        return;
    }
    title_->SetLabel(c->title);
    const std::string peer = host_.peer ? host_.peer() : std::string();
    const SendEditorContext context = host_.context ? host_.context() : SendEditorContext();
    const PictureGear* gear = timesGear();
    wxString lines;
    // The ways it can go, a row each; the rest two to a row, so all fit
    // the pane at 1366 × 768.
    wxBoxSizer* pair = nullptr;
    auto make = [this](int action, const wxString& label, bool enable, const wxString& tip) {
        auto* b = new wxButton(side_, wxID_ANY, label);
        b->Enable(enable);
        if (!tip.empty()) b->SetToolTip(tip);
        b->Bind(wxEVT_BUTTON, [this, action](wxCommandEvent&) { CallAfter([this, action]() { act(action); }); });
        return b;
    };
    auto button = [this, make](int action, const wxString& label, bool enable = true, const wxString& tip = wxString()) {
        actions_->Add(make(action, label, enable, tip), 0, wxEXPAND | wxBOTTOM, 4);
    };
    auto half = [this, make, &pair](int action, const wxString& label, bool enable = true, const wxString& tip = wxString()) {
        if (pair == nullptr)
        {
            pair = new wxBoxSizer(wxHORIZONTAL);
            actions_->Add(pair, 0, wxEXPAND | wxBOTTOM, 4);
            pair->Add(make(action, label, enable, tip), 1, wxEXPAND);
        }
        else
        {
            pair->Add(make(action, label, enable, tip), 1, wxEXPAND | wxLEFT, 4);
            pair = nullptr;
        }
    };
    if (shelf_ == SENT)
    {
        for (const picture::SentPicture& s : sent_)
        {
            if (s.path != c->key) continue;
            lines = wxString::Format(_("Sent %s\n%s"), whenText(s.sentMs), utf8(bytesText(s.bytes)));
        }
        auto t = sentThumbs_.find(c->key);
        if (t != sentThumbs_.end() && t->second.IsOk()) view_->setImage(t->second, false);
        else view_->setNote(_("Reading the picture..."));
        button(ACT_BROADCAST, _("Broadcast again..."));
        button(ACT_SEND_PEER, peer.empty() ? wxString(_("Send in a session...")) : wxString::Format(_("Send to %s..."), utf8(peer)),
               !peer.empty(), peer.empty() ? _("Call a station first") : wxString());
        button(ACT_KEEP, _("Keep as a Send..."), true, _("Keep this picture on the Ready shelf, to send whenever you like"));
        half(ACT_VIEW, _("View"));
    }
    else
    {
        const Send* s = maker_.find(c->key);
        if (s == nullptr) return;
        wxImage big = maker_.thumb(s->id);
        if (s->ready() || s->id != maker_.making() || !view_->IsShown()) view_->setImage(big, false);
        if (s->ready())
        {
            lines = wxString::Format(wxString::FromUTF8("%s, %d \xc3\x97 %d, %s"),
                                     utf8(bytesText(s->bytes)), s->width, s->height,
                                     s->codec == Send::Codec::CoolChic ? "Cool-chic" : "JPEG 2000");
            if (s->seconds > 0)
                lines += "\n" + wxString::Format(_("Made for %s in %s"),
                                                 utf8(ragtime::gearbox::formatDuration(s->seconds)), utf8(s->gear));
            if (s->makeSeconds >= 1.0)
                lines += "\n" + wxString::Format(_("Took %s to make, %s"),
                                                 utf8(ragtime::gearbox::formatDuration(s->makeSeconds)), whenText(s->madeMs));
            if (gear != nullptr)
            {
                std::vector<uint8_t> stream;
                maker_.stream(s->id, stream);
                SendFit fit = fitSend(stream, s->file, context.callsign, gear->mode, s->seconds, true);
                lines += "\n" + wxString::Format(_("In %s: %s"), utf8(gear->words), fitWords(fit));
                if (fit.cut())
                    lines += "\n" + wxString::Format(_("(%s of %s, a little softer)"), utf8(bytesText(fit.goes)),
                                                     utf8(bytesText(fit.whole)));
            }
            if (!s->caption.empty()) lines += "\n" + wxString::Format(_("Caption: %s"), utf8(s->caption));
            button(ACT_BROADCAST, _("Broadcast..."));
            button(ACT_SEND_PEER, peer.empty() ? wxString(_("Send in a session...")) : wxString::Format(_("Send to %s..."), utf8(peer)),
                   !peer.empty(), peer.empty() ? _("Call a station first") : wxString());
            if (gear != nullptr && gear->mode.name != s->mode)
                button(ACT_REMAKE, _("Make it again for this gear"), true,
                       wxString::Format(_("Make a copy fitted whole to the time it was made for in %s, in the "
                                          "background"),
                                        utf8(gear->words)));
            half(ACT_EDIT, _("Edit..."));
            half(ACT_DELETE, _("Delete"));
        }
        else
        {
            lines = s->codec == Send::Codec::CoolChic ? "Cool-chic" : "JPEG 2000";
            lines += ", " + wxString::Format(_("at most %s"), utf8(bytesText(s->budget)));
            lines += "\n" + wxString::Format(_("Made for %s in %s"), utf8(ragtime::gearbox::formatDuration(s->seconds)),
                                             utf8(s->gear));
            if (s->state == Send::State::Failed)
            {
                lines += "\n" + wxString::Format(_("Couldn't be made: %s"), utf8(s->error));
                button(ACT_RETRY, _("Try again"));
            }
            half(ACT_EDIT, _("Edit..."));
            half(ACT_DELETE, _("Delete"));
        }
    }
    details_->SetLabel(lines);
    details_->Wrap(FromDIP(280));
    side_->Layout();
    side_->GetParent()->Layout();
}

void SendsFrame::cardMenu(int index)
{
    (void)index;
    wxMenu menu;
    const std::string peer = host_.peer ? host_.peer() : std::string();
    auto add = [&menu, this](int action, const wxString& label, bool enable = true) {
        menu.Append(1000 + action, label);
        menu.Enable(1000 + action, enable);
        menu.Bind(wxEVT_MENU, [this, action](wxCommandEvent&) { CallAfter([this, action]() { act(action); }); },
                  1000 + action);
    };
    const wxString sendPeer = peer.empty() ? wxString(_("Send in a session...")) : wxString::Format(_("Send to %s..."), utf8(peer));
    if (shelf_ == SENT)
    {
        add(ACT_BROADCAST, _("Broadcast again..."));
        add(ACT_SEND_PEER, sendPeer, !peer.empty());
        add(ACT_KEEP, _("Keep as a Send..."));
        add(ACT_VIEW, _("View"));
    }
    else
    {
        const Send* s = maker_.find(keyPicked());
        if (s == nullptr) return;
        if (s->ready())
        {
            add(ACT_BROADCAST, _("Broadcast..."));
            add(ACT_SEND_PEER, sendPeer, !peer.empty());
        }
        if (s->state == Send::State::Failed) add(ACT_RETRY, _("Try again"));
        add(ACT_EDIT, _("Edit..."));
        menu.AppendSeparator();
        add(ACT_DELETE, _("Delete"));
    }
    PopupMenu(&menu);
}

void SendsFrame::act(int action)
{
    const std::string key = keyPicked();
    if (key.empty()) return;
    switch (action)
    {
        case ACT_BROADCAST:
        case ACT_SEND_PEER:
        {
            const bool broadcast = action == ACT_BROADCAST;
            if (shelf_ == SENT)
            {
                if (host_.sendSent) host_.sendSent(key, broadcast);
            }
            else if (host_.sendSend)
                host_.sendSend(key, broadcast);
            break;
        }
        case ACT_EDIT:
            if (host_.editSend) host_.editSend(key);
            break;
        case ACT_REMAKE:
        {
            const Send* s = maker_.find(key);
            const PictureGear* gear = timesGear();
            if (s == nullptr || gear == nullptr) return;
            const SendEditorContext context = host_.context ? host_.context() : SendEditorContext();
            const int seconds = s->seconds > 0 ? s->seconds : picture::DEFAULT_SECONDS;
            const uint64_t budget = picture::broadcastBytesFor(seconds, s->file, context.callsign, gear->mode);
            if (budget == 0)
            {
                wxMessageBox(wxString::Format(_("Too slow: in %s not even a small picture fits in %s."), utf8(gear->words),
                                              utf8(ragtime::gearbox::formatDuration(seconds))),
                             GetTitle(), wxOK | wxICON_INFORMATION, this);
                return;
            }
            std::string id, error;
            if (!maker_.copy(key, seconds, gear->mode.name, gear->words, budget, id, error))
            {
                wxMessageBox(utf8(error), GetTitle(), wxOK | wxICON_WARNING, this);
                return;
            }
            show(MAKING, id);
            break;
        }
        case ACT_RETRY:
            maker_.retry(key);
            break;
        case ACT_DELETE:
        {
            const Send* s = maker_.find(key);
            if (s == nullptr) return;
            wxMessageDialog ask(this, wxString::Format(_("Delete the Send \"%s\"?"), utf8(s->name)), GetTitle(),
                                wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION);
            ask.SetYesNoLabels(_("Delete"), _("Keep"));
            if (ask.ShowModal() != wxID_YES) return;
            maker_.remove(key);
            break;
        }
        case ACT_KEEP:
            if (host_.keepSent) host_.keepSent(key);
            break;
        case ACT_VIEW:
            if (host_.viewSent) host_.viewSent(key);
            break;
        default: break;
    }
}
