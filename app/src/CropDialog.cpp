#include "CropDialog.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/panel.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "Html.h"
#include "Language.h"
#include "Pictures.h"

namespace picture = ragtime::picture;
using picture::CropBox;

// The picture, and the box over it.
class CropView : public wxPanel
{
public:
    CropView(wxWindow* parent, const picture::Image& image)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                  wxFULL_REPAINT_ON_RESIZE | wxWANTS_CHARS | wxBORDER_NONE)
        , box(image.width, image.height)
        , width_(image.width)
        , height_(image.height)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(FromDIP(wxSize(640, 400)));
        // A photo's twelve million pixels are far more than the window has.
        int w = 0, h = 0;
        picture::fitWithin(image.width, image.height, 1600, w, h);
        bitmap_ = wxGraphicsRenderer::GetDefaultRenderer()->CreateBitmapFromImage(
            toWxImage(w == image.width ? image : picture::downscale(image, w, h, 0.0)));
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) { paint(); });
        Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) {
            SetFocus();
            const wxPoint2DDouble p = toPicture(e.GetPosition());
            box.press(p.m_x, p.m_y, reach());
            if (box.dragging() && !HasCapture()) CaptureMouse();
        });
        Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
            box.release();
            if (HasCapture()) ReleaseMouse();
        });
        Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) { box.release(); });
        Bind(wxEVT_MOTION, [this](wxMouseEvent& e) {
            const wxPoint2DDouble p = toPicture(e.GetPosition());
            if (!box.dragging()) pointer(box.at(p.m_x, p.m_y, reach()));
            else if (box.drag(p.m_x, p.m_y)) moved();
        });
        Bind(wxEVT_MOUSEWHEEL, [this](wxMouseEvent& e) {
            if (e.GetWheelDelta() == 0 || box.dragging()) return;
            box.zoom(std::pow(1.1, -(double)e.GetWheelRotation() / e.GetWheelDelta()));
            moved();
        });
        Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
            const double step = std::max(1.0, std::round(1.0 / scale())) * (e.ShiftDown() ? 10 : 1);
            switch (e.GetKeyCode())
            {
                case WXK_TAB:
                    Navigate(e.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
                    return;
                case WXK_LEFT: nudge(-step, 0); return;
                case WXK_RIGHT: nudge(step, 0); return;
                case WXK_UP: nudge(0, -step); return;
                case WXK_DOWN: nudge(0, step); return;
                case WXK_NUMPAD_ADD: box.zoom(1.05); moved(); return;
                case WXK_NUMPAD_SUBTRACT: box.zoom(1 / 1.05); moved(); return;
                default: break;
            }
            if (e.GetUnicodeKey() == '+' || e.GetUnicodeKey() == '=') box.zoom(1.05);
            else if (e.GetUnicodeKey() == '-') box.zoom(1 / 1.05);
            else
            {
                e.Skip();
                return;
            }
            moved();
        });
    }

    void moved()
    {
        Refresh();
        if (onMove) onMove();
    }

    CropBox box;
    std::function<void()> onMove;

private:
    double scale() const
    {
        const wxSize room = GetClientSize() - FromDIP(wxSize(16, 16));
        return std::max(0.001, std::min(4.0, std::min((double)room.x / width_, (double)room.y / height_)));
    }
    wxPoint2DDouble corner() const
    {
        const wxSize room = GetClientSize();
        return wxPoint2DDouble(std::round((room.x - width_ * scale()) / 2), std::round((room.y - height_ * scale()) / 2));
    }
    wxPoint2DDouble toPicture(const wxPoint& at) const
    {
        const wxPoint2DDouble c = corner();
        return wxPoint2DDouble((at.x - c.m_x) / scale(), (at.y - c.m_y) / scale());
    }
    double reach() const { return FromDIP(8) / scale(); }
    void nudge(double dx, double dy)
    {
        const picture::Rect r = box.rect();
        box.press(r.x + r.width / 2.0, r.y + r.height / 2.0, 0);
        box.drag(r.x + r.width / 2.0 + dx, r.y + r.height / 2.0 + dy);
        box.release();
        moved();
    }
    void pointer(const CropBox::Hold& hold)
    {
        wxStockCursor cursor = wxCURSOR_ARROW;
        if (hold.held)
        {
            if (hold.across == 0 && hold.down == 0) cursor = wxCURSOR_SIZING;
            else if (hold.down == 0) cursor = wxCURSOR_SIZEWE;
            else if (hold.across == 0) cursor = wxCURSOR_SIZENS;
            else cursor = hold.across == hold.down ? wxCURSOR_SIZENWSE : wxCURSOR_SIZENESW;
        }
        SetCursor(cursor == wxCURSOR_ARROW ? wxNullCursor : wxCursor(cursor));
    }
    void paint()
    {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(wxBrush(blendColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW),
                                             wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT), 0.12)));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc || bitmap_.IsNull()) return;
        const double s = scale();
        const wxPoint2DDouble c = corner();
        const double w = width_ * s, h = height_ * s;
        gc->SetInterpolationQuality(wxINTERPOLATION_BEST);
        gc->DrawBitmap(bitmap_, c.m_x, c.m_y, w, h);
        const picture::Rect r = box.rect();
        const double x = c.m_x + r.x * s, y = c.m_y + r.y * s, bw = r.width * s, bh = r.height * s;
        // What goes is dimmed.
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(wxColour(0, 0, 0, 150)));
        wxGraphicsPath round = gc->CreatePath();
        round.AddRectangle(c.m_x, c.m_y, w, h);
        round.AddRectangle(x, y, bw, bh);
        gc->FillPath(round, wxODDEVEN_RULE);
        // The box, its thirds, and a grip on each corner and edge.
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->SetPen(wxPen(wxColour(255, 255, 255, 70), 1));
        for (int i = 1; i < 3; i++)
        {
            gc->StrokeLine(x + bw * i / 3, y, x + bw * i / 3, y + bh);
            gc->StrokeLine(x, y + bh * i / 3, x + bw, y + bh * i / 3);
        }
        gc->SetPen(wxPen(wxColour(0, 0, 0, 160), FromDIP(3)));
        gc->DrawRectangle(x, y, bw, bh);
        gc->SetPen(wxPen(wxColour(255, 255, 255, 235), FromDIP(1)));
        gc->DrawRectangle(x, y, bw, bh);
        gc->SetPen(wxPen(wxColour(0, 0, 0, 200), 1));
        gc->SetBrush(wxBrush(wxColour(255, 255, 255, 235)));
        const double side = FromDIP(8);
        for (int j = 0; j < 3; j++)
            for (int i = 0; i < 3; i++)
                if (i != 1 || j != 1)
                    gc->DrawRectangle(x + bw * i / 2 - side / 2, y + bh * j / 2 - side / 2, side, side);
    }

    int width_;
    int height_;
    wxGraphicsBitmap bitmap_;
};

namespace
{

struct Shape
{
    const char* words;
    double shape;               // 0 any, -1 the picture's own
};
const Shape SHAPES[] = {
    {wxTRANSLATE("Any shape"), 0.0}, {wxTRANSLATE("The picture's shape"), -1.0}, {wxTRANSLATE("Square"), 1.0},
    {"4:3", 4.0 / 3.0},              {"3:2", 3.0 / 2.0},                         {"16:9", 16.0 / 9.0},
    {"3:4", 3.0 / 4.0},              {"2:3", 2.0 / 3.0},                         {"9:16", 9.0 / 16.0},
};

} // namespace

CropDialog::CropDialog(wxWindow* parent, const picture::Image& image, const picture::Part& part)
    : wxDialog(parent, wxID_ANY, _("Crop"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , picture_(image)
{
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    auto* note = new wxStaticText(this, wxID_ANY, _("Drag the box, its edges or its corners. The wheel sizes it."));
    sizer->Add(note, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);
    view_ = new CropView(this, image);
    view_->box.set(picture::partOf(part, image.width, image.height));
    sizer->Add(view_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);

    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(new wxStaticText(this, wxID_ANY, _("Shape:")), 0, wxALIGN_CENTER_VERTICAL);
    shape_ = new wxChoice(this, wxID_ANY);
    for (const Shape& s : SHAPES)
    {
        const bool figures = s.shape > 0.0 && s.shape != 1.0;
        shape_->Append(figures ? wxString(s.words) : wxGetTranslation(s.words));
    }
    shape_->SetSelection(0);
    shape_->SetToolTip(_("Keep the box to a shape as you size it"));
    row->Add(shape_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    auto* square = new wxButton(this, wxID_ANY, _("Best square"));
    square->SetToolTip(_("The biggest square, where the most is going on"));
    auto* subject = new wxButton(this, wxID_ANY, _("Subject"));
    subject->SetToolTip(_("Close round what stands out from the background"));
    auto* whole = new wxButton(this, wxID_ANY, _("Whole picture"));
    for (wxButton* b : {square, subject, whole}) row->Add(b, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
    row->AddStretchSpacer();
    size_ = new wxStaticText(this, wxID_ANY,
                             wxString::Format(wxString::FromUTF8("%d \xc3\x97 %d"), image.width, image.height),
                             wxDefaultPosition, wxDefaultSize, wxALIGN_RIGHT | wxST_NO_AUTORESIZE);
    size_->SetMinSize(size_->GetBestSize());
    row->Add(size_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 12);
    sizer->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 12);

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    buttons->Add(new wxButton(this, wxID_CANCEL, _("Cancel")), 0);
    auto* ok = new wxButton(this, wxID_OK, _("Crop"));
    ok->SetDefault();
    buttons->Add(ok, 0, wxLEFT, 8);
    sizer->Add(buttons, 0, wxEXPAND | wxALL, 12);
    SetSizerAndFit(sizer);
    SetMinSize(GetSize());
    CentreOnParent();

    view_->onMove = [this]() { show(); };
    shape_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        const double shape = SHAPES[std::max(0, shape_->GetSelection())].shape;
        view_->box.setShape(shape < 0.0 ? (double)picture_.width / picture_.height : shape);
        view_->moved();
    });
    square->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        wxBusyCursor busy;
        view_->box.set(picture::squareCrop(picture_));
        view_->box.setShape(1.0);
        view_->moved();
    });
    subject->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        wxBusyCursor busy;
        view_->box.setShape(0.0);
        view_->box.set(picture::subjectCrop(picture_));
        view_->moved();
    });
    whole->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        view_->box.setShape(0.0);
        view_->box.set(picture::Rect{0, 0, picture_.width, picture_.height});
        view_->moved();
    });
    show();
    view_->SetFocus();
}

picture::Part CropDialog::part() const
{
    return view_->box.whole() ? picture::Part() : picture::partFrom(view_->box.rect(), picture_.width, picture_.height);
}

void CropDialog::show()
{
    // The list says the shape held, whoever set it.
    const double held = view_->box.shape();
    int which = 0;
    for (size_t i = 0; i < WXSIZEOF(SHAPES); i++)
    {
        const double shape = SHAPES[i].shape < 0.0 ? (double)picture_.width / picture_.height : SHAPES[i].shape;
        if (held > 0.0 && std::fabs(shape - held) < 1e-9 && (which == 0 || shape_->GetSelection() == (int)i))
            which = (int)i;
    }
    if (shape_->GetSelection() != which) shape_->SetSelection(which);
    const picture::Rect r = view_->box.rect();
    size_->SetLabel(wxString::Format(wxString::FromUTF8("%d \xc3\x97 %d"), r.width, r.height));
}
