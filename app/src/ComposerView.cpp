#include "ComposerView.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <wx/dcbuffer.h>
#include <wx/settings.h>

#include "Html.h"
#include "Language.h"
#include "Pictures.h"

namespace overlay = ragtime::overlay;
using overlay::Composer;

ComposerView::ComposerView(wxWindow* parent, const wxSize& minSize, std::shared_ptr<overlay::Painter> painter)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, minSize, wxFULL_REPAINT_ON_RESIZE | wxWANTS_CHARS | wxBORDER_NONE)
    , painter_(painter)
    , composer_(std::move(painter))
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(minSize);
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) { paint(); });
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
        Refresh();
        e.Skip();
    });
    for (auto type : {wxEVT_SET_FOCUS, wxEVT_KILL_FOCUS})
        Bind(type, [this](wxFocusEvent& e) {
            Refresh();
            e.Skip();
        });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) {
        SetFocus();
        if (base_.empty()) return;
        composer_.press(toPicture(e.GetPosition()), grip());
        if (composer_.dragging() && !HasCapture()) CaptureMouse();
        pickedAnother();
    });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
        composer_.release();
        if (HasCapture()) ReleaseMouse();
    });
    Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) { composer_.release(); });
    Bind(wxEVT_MOTION, [this](wxMouseEvent& e) {
        if (!composer_.dragging())
            pointer(e.GetPosition());
        else if (composer_.drag(toPicture(e.GetPosition()), e.ShiftDown()))
            changed();
    });
    Bind(wxEVT_LEFT_DCLICK, [this](wxMouseEvent&) {
        if (composer_.picked() >= 0 && onOpen) onOpen();
    });
    Bind(wxEVT_CONTEXT_MENU, [this](wxContextMenuEvent& e) {
        if (base_.empty()) return;
        // From the keyboard, for what is picked already.
        if (e.GetPosition() != wxDefaultPosition)
        {
            const Composer::Hit hit = composer_.hit(toPicture(ScreenToClient(e.GetPosition())), grip());
            SetFocus();
            composer_.pick(hit.index);
            pickedAnother();
        }
        if (composer_.picked() >= 0 && onMenu) onMenu();
    });
    Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
        if (!key(e)) e.Skip();
    });
}

void ComposerView::setBase(const ragtime::picture::Image& base)
{
    base_ = base;
    if (!base_.empty()) composer_.setCanvas(base_.width, base_.height);
    stale_ = true;
    Refresh();
}

void ComposerView::setNote(const wxString& note)
{
    note_ = note;
    Refresh();
}

void ComposerView::changed()
{
    stale_ = true;
    Refresh();
    if (onPick) onPick();
    if (onChange) onChange();
}

void ComposerView::pickedAnother()
{
    Refresh();
    if (onPick) onPick();
}

double ComposerView::scale() const
{
    if (base_.empty()) return 1.0;
    // Room round it for the grips at its edges. A small picture shows at most
    // four screen pixels to its one.
    const wxSize room = GetClientSize() - FromDIP(wxSize(12, 12));
    return std::max(0.01, std::min(4.0, std::min((double)room.x / base_.width, (double)room.y / base_.height)));
}

wxPoint2DDouble ComposerView::corner() const
{
    const wxSize room = GetClientSize();
    const double s = scale();
    return wxPoint2DDouble(std::round((room.x - base_.width * s) / 2.0), std::round((room.y - base_.height * s) / 2.0));
}

overlay::Point ComposerView::toPicture(const wxPoint& at) const
{
    const wxPoint2DDouble c = corner();
    return overlay::Point{(at.x - c.m_x) / scale(), (at.y - c.m_y) / scale()};
}

wxPoint2DDouble ComposerView::toScreen(const overlay::Point& at) const
{
    const wxPoint2DDouble c = corner();
    return wxPoint2DDouble(c.m_x + at.x * scale(), c.m_y + at.y * scale());
}

double ComposerView::grip() const
{
    return FromDIP(11) / scale();
}

void ComposerView::pointer(const wxPoint& at)
{
    wxStockCursor cursor = wxCURSOR_ARROW;
    if (!base_.empty())
    {
        const Composer::Hit hit = composer_.hit(toPicture(at), grip());
        switch (hit.part)
        {
            case Composer::Part::Nothing: break;
            case Composer::Part::Inside: cursor = wxCURSOR_SIZING; break;
            case Composer::Part::Turn: cursor = wxCURSOR_HAND; break;
            case Composer::Part::Corner:
            {
                // The way that corner points, as the item is turned.
                const double turn = overlay::rotationOf(*composer_.item());
                const int eighths = (int)std::lround(turn / 45.0) + (hit.corner % 2 == 0 ? 3 : 1);
                const wxStockCursor ways[] = {wxCURSOR_SIZEWE, wxCURSOR_SIZENESW, wxCURSOR_SIZENS, wxCURSOR_SIZENWSE};
                cursor = ways[((eighths % 4) + 4) % 4];
                break;
            }
        }
    }
    SetCursor(cursor == wxCURSOR_ARROW ? wxNullCursor : wxCursor(cursor));
}

bool ComposerView::key(wxKeyEvent& event)
{
    const int code = event.GetKeyCode();
    if (code == WXK_TAB)
    {
        // wxWANTS_CHARS keeps the arrows here, and Tab with them.
        Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
        return true;
    }
    if (composer_.picked() < 0 || event.ControlDown() || event.AltDown()) return false;
    const bool big = event.ShiftDown();
    const double step = big ? 10 : 1;
    const double by = big ? 1.1 : 1.02;
    bool moved = false;
    switch (code)
    {
        case WXK_LEFT: moved = composer_.nudge(-step, 0); break;
        case WXK_RIGHT: moved = composer_.nudge(step, 0); break;
        case WXK_UP: moved = composer_.nudge(0, -step); break;
        case WXK_DOWN: moved = composer_.nudge(0, step); break;
        case WXK_DELETE:
        case WXK_NUMPAD_DELETE:
        case WXK_BACK:
            composer_.remove();
            moved = true;
            break;
        case WXK_NUMPAD_ADD: moved = composer_.scale(by); break;
        case WXK_NUMPAD_SUBTRACT: moved = composer_.scale(1.0 / by); break;
        default:
            // By what is typed, as where + and [ are differs by keyboard.
            switch (event.GetUnicodeKey())
            {
                case '+':
                case '=': moved = composer_.scale(by); break;
                case '-':
                case '_': moved = composer_.scale(1.0 / by); break;
                case '[':
                case '{': moved = composer_.turn(big ? 15 : 1); break;
                case ']':
                case '}': moved = composer_.turn(big ? -15 : -1); break;
                default: return false;
            }
    }
    if (moved) changed();
    return true;
}

void ComposerView::paint()
{
    wxAutoBufferedPaintDC dc(this);
    const wxColour back = blendColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW),
                                      wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT), 0.12);
    dc.SetBackground(wxBrush(back));
    dc.Clear();
    const wxSize room = GetClientSize();
    if (base_.empty())
    {
        if (note_.empty()) return;
        dc.SetTextForeground(secondaryText());
        dc.SetFont(GetFont());
        const wxSize text = dc.GetTextExtent(note_);
        dc.DrawText(note_, (room.x - text.x) / 2, (room.y - text.y) / 2);
        return;
    }
    if (stale_)
    {
        bitmap_ = wxGraphicsRenderer::GetDefaultRenderer()->CreateBitmapFromImage(toWxImage(painted()));
        stale_ = false;
    }
    std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
    if (!gc || bitmap_.IsNull()) return;
    const double s = scale();
    const wxPoint2DDouble at = corner();
    gc->SetInterpolationQuality(s >= 2.0 ? wxINTERPOLATION_NONE : wxINTERPOLATION_BEST);
    gc->DrawBitmap(bitmap_, at.m_x, at.m_y, base_.width * s, base_.height * s);

    // A picture that isn't there is never painted, so nothing is sent in its
    // place; here it shows as a frame, to find and move.
    const std::vector<overlay::Item>& items = composer_.layout().items;
    for (const overlay::Item& item : items)
    {
        const overlay::ImageItem* image = std::get_if<overlay::ImageItem>(&item);
        if (image == nullptr || painter_->pictureOf(*image)) continue;
        const overlay::Box box = painter_->box(item, base_.width, base_.height);
        const wxPoint2DDouble middle = toScreen({box.middleX(), box.middleY()});
        const double w = box.width * s, h = box.height * s;
        gc->PushState();
        gc->Translate(middle.m_x, middle.m_y);
        gc->Rotate(-overlay::rotationOf(item) * 3.14159265358979323846 / 180.0);
        gc->SetPen(wxPen(wxColour(255, 255, 255, 200), 1, wxPENSTYLE_SHORT_DASH));
        gc->SetBrush(wxBrush(wxColour(40, 40, 40, 200)));
        gc->DrawRectangle(-w / 2, -h / 2, w, h);
        gc->Clip(-w / 2, -h / 2, w, h);
        gc->SetFont(GetFont().Smaller(), *wxWHITE);
        const wxString words = image->source == overlay::LAST_RECEIVED ? _("None received yet") : _("Not found");
        double tw = 0, th = 0;
        gc->GetTextExtent(words, &tw, &th);
        gc->DrawText(words, -tw / 2, -th / 2);
        gc->PopState();
    }

    Composer::Grips grips;
    if (!composer_.grips(grip(), grips)) return;
    // In two tones, to show on any picture.
    const double side = FromDIP(8);
    wxGraphicsPath outline = gc->CreatePath();
    for (size_t i = 0; i < 4; i++)
    {
        const wxPoint2DDouble p = toScreen(grips.corners[i]);
        if (i == 0) outline.MoveToPoint(p);
        else outline.AddLineToPoint(p);
    }
    outline.CloseSubpath();
    gc->SetPen(wxPen(wxColour(0, 0, 0, 160), FromDIP(3)));
    gc->StrokePath(outline);
    gc->SetPen(HasFocus() ? wxPen(wxColour(255, 255, 255, 230), FromDIP(1))
                          : wxPen(wxColour(255, 255, 255, 230), FromDIP(1), wxPENSTYLE_SHORT_DASH));
    gc->StrokePath(outline);
    gc->SetPen(wxPen(wxColour(0, 0, 0, 200), FromDIP(1)));
    gc->SetBrush(wxBrush(wxColour(255, 255, 255, 235)));
    for (const overlay::Point& corner : grips.corners)
    {
        const wxPoint2DDouble p = toScreen(corner);
        gc->DrawRectangle(p.m_x - side / 2, p.m_y - side / 2, side, side);
    }
    const wxPoint2DDouble turn = toScreen(grips.turn);
    const double round = side * 1.3;
    gc->DrawEllipse(turn.m_x - round / 2, turn.m_y - round / 2, round, round);
}
