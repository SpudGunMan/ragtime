#include "ItemBar.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/clrpicker.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/textdlg.h>
#include <wx/tglbtn.h>
#include <wx/utils.h>

#include "ComposerView.h"
#include "Language.h"

namespace overlay = ragtime::overlay;
using overlay::Composer;
using overlay::ImageItem;
using overlay::RectItem;
using overlay::TextItem;

namespace
{

wxString utf8(const std::string& text)
{
    return wxString::FromUTF8(text);
}

// The kinds of fill, as the lists have them.
enum Kind
{
    NONE = 0,
    SOLID,
    LINEAR,
    RADIAL
};
int kindOf(const std::string& kind, const std::string& gradient)
{
    if (kind == "none") return NONE;
    if (kind == "gradient") return gradient == "radial" ? RADIAL : LINEAR;
    return SOLID;
}
void setKind(int to, std::string& kind, std::string& gradient)
{
    kind = to == NONE ? "none" : to == SOLID ? "solid" : "gradient";
    if (to == LINEAR) gradient = "linear";
    if (to == RADIAL) gradient = "radial";
}

const char* const FONTS[] = {"", "sans-serif", "serif", "monospace", "cursive"};
const char* const ALIGNS[] = {"left", "center", "right"};

// An outline's width on text, where there is one again after None.
constexpr double TEXT_LINE = 0.12;

enum
{
    ID_FRONT = wxID_HIGHEST + 7400,
    ID_UP,
    ID_DOWN,
    ID_BACK,
    ID_PLAIN,
    ID_REMOVE,
    ID_SAVE_TEMPLATE,
    ID_TEMPLATES_FOLDER,
    ID_TEMPLATE_FIRST
};

std::string hex(const wxColour& colour)
{
    return std::string(colour.GetAsString(wxC2S_HTML_SYNTAX).Lower().utf8_str());
}
wxColour colourOf(const std::string& text)
{
    overlay::Colour c;
    return overlay::parseColour(text, c) ? wxColour(c.r, c.g, c.b) : *wxWHITE;
}

} // namespace

// The picked item changed by what the operator did to a control, if it is of
// that kind.
template <typename T>
void ItemBar::edit(const std::function<void(T&)>& change)
{
    if (reading_) return;
    T* item = view_.composer().itemAs<T>();
    if (item == nullptr) return;
    change(*item);
    view_.changed();
}

ItemBar::ItemBar(wxWindow* parent, ComposerView& view, Host host)
    : wxPanel(parent)
    , view_(view)
    , host_(std::move(host))
{
    const int gap = FromDIP(6);
    auto* sizer = new wxBoxSizer(wxVERTICAL);
    auto label = [this](const wxString& words) { return new wxStaticText(this, wxID_ANY, words); };
    auto button = [this](const wxString& words, const wxString& tip) {
        auto* b = new wxButton(this, wxID_ANY, words, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
        // GTK's fit its words with no room at the sides.
        b->SetMinSize(b->GetBestSize() + FromDIP(wxSize(12, 4)));
        b->SetToolTip(tip);
        return b;
    };
    auto spin = [this](int least, int most, const wxString& tip) {
        auto* s = new wxSpinCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, least, most,
                                 least);
        // Only as wide as its figures.
        s->SetInitialSize(s->GetSizeFromTextSize(s->GetTextExtent("-1800").x));
        s->SetToolTip(tip);
        return s;
    };
    auto row = [&]() {
        auto* r = new wxBoxSizer(wxHORIZONTAL);
        sizer->Add(r, 0, wxEXPAND | wxTOP, gap);
        return r;
    };

    // What can be put on it.
    auto* add = row();
    auto* text = button(_("+ Text"), _("Put text on the picture"));
    auto* box = button(_("+ Box"), _("Put a box on the picture"));
    auto* picture = button(_("+ Picture..."), _("Put a smaller picture on it"));
    received_ = button(_("+ Last received"), _("Put the picture last received on it, small, to send back"));
    templates_ = button(_("Templates") + wxString::FromUTF8(" \xe2\x96\xbe"),
                        _("Layouts to start from, and this one kept as one"));
    for (wxButton* b : {text, box, picture, received_}) add->Add(b, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, gap);
    add->AddStretchSpacer();
    add->Add(templates_, 0, wxALIGN_CENTER_VERTICAL);

    // The picked one's words, and its place among the others.
    auto* words = row();
    text_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE);
    text_->SetInitialSize(wxSize(FromDIP(200), text_->GetCharHeight() * 2 + FromDIP(14)));
    text_->SetToolTip(_("The picked text's words, on as many lines as you like. {mycall}, {grid} and {date} are "
                        "filled in when the picture is made"));
    words->Add(text_, 1, wxEXPAND);
    auto* side = new wxBoxSizer(wxVERTICAL);
    order_ = button(_("Order") + wxString::FromUTF8(" \xe2\x96\xbe"), _("In front of the others, or behind them"));
    remove_ = button(_("Remove"), _("Take the picked one off the picture (Delete)"));
    side->Add(order_, 0, wxEXPAND);
    side->Add(remove_, 0, wxEXPAND | wxTOP, FromDIP(2));
    words->Add(side, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);

    // Its letters.
    auto* letters = row();
    auto toggle = [&](const wxString& letter, const wxString& tip, const wxFont& font) {
        auto* t = new wxToggleButton(this, wxID_ANY, letter, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
        t->SetFont(font);
        t->SetToolTip(tip);
        letters->Add(t, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(2));
        return t;
    };
    bold_ = toggle("B", _("Bold"), GetFont().Bold());
    italic_ = toggle("I", _("Italic"), GetFont().Italic());
    underline_ = toggle("U", _("Underlined"), GetFont().Underlined());
    font_ = new wxChoice(this, wxID_ANY);
    for (const wxString& name : {_("Plain font"), _("Sans serif"), _("Serif"), _("Monospace"), _("Cursive")})
        font_->Append(name);
    font_->SetToolTip(_("The letters' kind: this computer's font of it is used"));
    letters->Add(font_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    align_ = new wxChoice(this, wxID_ANY);
    for (const wxString& name : {_("Left"), _("Centre"), _("Right")}) align_->Append(name);
    align_->SetToolTip(_("Where its lines meet when there is more than one"));
    letters->Add(align_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    letters->AddStretchSpacer();
    size_ = spin(1, 3000, _("How tall the letters are, in the picture's pixels"));
    letters->Add(label(_("Size:")), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    letters->Add(size_, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);

    // Its fill and outline, in columns, the labels by their colons.
    auto* grid = new wxFlexGridSizer(5, FromDIP(4), gap);
    auto paint = [&](const wxString& words, const wxString& tip) {
        Paint p;
        grid->Add(label(words), 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
        p.kind = new wxChoice(this, wxID_ANY);
        for (const wxString& kind : {_("None"), _("Plain"), _("Gradient"), _("Round gradient")}) p.kind->Append(kind);
        p.kind->SetToolTip(tip);
        p.first = new wxColourPickerCtrl(this, wxID_ANY, *wxWHITE);
        p.first->SetToolTip(_("Its colour, or a gradient's first"));
        p.second = new wxColourPickerCtrl(this, wxID_ANY, *wxBLACK);
        p.second->SetToolTip(_("A gradient's second colour"));
        p.angle = spin(-180, 180, _("The way a gradient runs, in degrees: 0 left to right, 90 bottom to top"));
        for (wxWindow* w : {static_cast<wxWindow*>(p.kind), static_cast<wxWindow*>(p.first),
                            static_cast<wxWindow*>(p.second), static_cast<wxWindow*>(p.angle)})
            grid->Add(w, 0, wxALIGN_CENTER_VERTICAL | (w == p.kind ? wxEXPAND : 0));
        return p;
    };
    fill_ = paint(_("Fill:"), _("What the letters or the box are filled with. Text with none is its outline alone"));
    line_ = paint(_("Outline:"), _("What goes round the letters, the box or the picture"));
    auto* looks = row();
    looks->Add(grid, 0);
    looks->AddStretchSpacer();
    auto* figures = new wxFlexGridSizer(2, FromDIP(4), gap);
    turn_ = spin(-180, 180, _("How far it is turned, in degrees, counter-clockwise"));
    figures->Add(label(_("Turn:")), 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
    figures->Add(turn_, 0, wxALIGN_CENTER_VERTICAL);
    width_ = spin(0, 500, _("The outline's width: on text, in hundredths of the letters' size; else in pixels"));
    widthLabel_ = label(_("Width:"));
    figures->Add(widthLabel_, 0, wxALIGN_CENTER_VERTICAL | wxALIGN_RIGHT);
    figures->Add(width_, 0, wxALIGN_CENTER_VERTICAL);
    looks->Add(figures, 0, wxLEFT, gap);
    SetSizer(sizer);

    text->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        view_.composer().addText("{mycall}");
        view_.changed();
        editText();
    });
    box->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        view_.composer().addBox();
        view_.changed();
        view_.SetFocus();
    });
    picture->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        const std::string path = host_.pickPicture ? host_.pickPicture() : std::string();
        if (path.empty()) return;
        view_.composer().addPicture(path);
        view_.changed();
        view_.SetFocus();
    });
    received_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        view_.composer().addPicture(overlay::LAST_RECEIVED);
        view_.changed();
        view_.SetFocus();
    });
    received_->Enable(host_.haveReceived && host_.haveReceived());
    templates_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { templatesMenu(); });
    order_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { itemMenu(); });
    remove_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        view_.composer().remove();
        view_.changed();
    });

    text_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) {
        edit<TextItem>([this](TextItem& t) { t.text = std::string(text_->GetValue().utf8_str()); });
    });
    // Tab goes on to the next control, as in the window's other fields.
    text_->Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& e) {
        if (e.GetKeyCode() != WXK_TAB || e.ControlDown()) e.Skip();
        else text_->Navigate(e.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
    });
    align_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        edit<TextItem>([this](TextItem& t) { t.align = ALIGNS[std::max(0, align_->GetSelection())]; });
    });
    bold_->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent&) {
        edit<TextItem>([this](TextItem& t) { t.bold = bold_->GetValue(); });
    });
    italic_->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent&) {
        edit<TextItem>([this](TextItem& t) { t.italic = italic_->GetValue(); });
    });
    underline_->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent&) {
        edit<TextItem>([this](TextItem& t) { t.underline = underline_->GetValue(); });
    });
    font_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        const int n = font_->GetSelection();
        if (n >= 0 && n < (int)WXSIZEOF(FONTS)) edit<TextItem>([n](TextItem& t) { t.fontFamily = FONTS[n]; });
    });
    size_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) {
        edit<TextItem>([this](TextItem& t) { t.size = (double)size_->GetValue() / view_.composer().height(); });
    });
    turn_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) {
        if (reading_ || view_.composer().item() == nullptr) return;
        overlay::setRotation(*view_.composer().item(), turn_->GetValue());
        view_.changed();
    });
    width_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) {
        const double across = width_->GetValue() / (double)view_.composer().width();
        edit<TextItem>([this](TextItem& t) { t.strokeWidth = width_->GetValue() / 100.0; });
        edit<RectItem>([across](RectItem& r) { r.strokeWidth = across; });
        edit<ImageItem>([across](ImageItem& i) { i.border = across; });
    });

    fill_.kind->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        const int kind = fill_.kind->GetSelection();
        edit<TextItem>([kind](TextItem& t) { setKind(kind, t.fillKind, t.fillGradient); });
        edit<RectItem>([kind](RectItem& r) { setKind(kind, r.fillKind, r.fillGradient); });
    });
    fill_.first->Bind(wxEVT_COLOURPICKER_CHANGED, [this](wxColourPickerEvent& e) {
        const std::string c = hex(e.GetColour());
        edit<TextItem>([&c](TextItem& t) { t.color = c; });
        edit<RectItem>([&c](RectItem& r) { r.fillColor = c; });
    });
    fill_.second->Bind(wxEVT_COLOURPICKER_CHANGED, [this](wxColourPickerEvent& e) {
        const std::string c = hex(e.GetColour());
        edit<TextItem>([&c](TextItem& t) { t.fillColor2 = c; });
        edit<RectItem>([&c](RectItem& r) { r.fillColor2 = c; });
    });
    fill_.angle->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) {
        const int angle = fill_.angle->GetValue();
        edit<TextItem>([angle](TextItem& t) { t.fillAngle = angle; });
        edit<RectItem>([angle](RectItem& r) { r.fillAngle = angle; });
    });
    line_.kind->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
        const int kind = line_.kind->GetSelection();
        // Text and pictures have an outline or none: the width says which.
        edit<TextItem>([kind](TextItem& t) {
            t.strokeWidth = kind == NONE ? 0.0 : t.strokeWidth > 0.0 ? t.strokeWidth : TEXT_LINE;
        });
        edit<ImageItem>([kind](ImageItem& i) {
            i.border = kind == NONE ? 0.0 : i.border > 0.0 ? i.border : ImageItem().border;
        });
        edit<RectItem>([kind](RectItem& r) { setKind(kind, r.strokeKind, r.strokeGradient); });
    });
    line_.first->Bind(wxEVT_COLOURPICKER_CHANGED, [this](wxColourPickerEvent& e) {
        const std::string c = hex(e.GetColour());
        edit<TextItem>([&c](TextItem& t) { t.strokeColor = c; });
        edit<RectItem>([&c](RectItem& r) { r.strokeColor = c; });
        edit<ImageItem>([&c](ImageItem& i) { i.borderColor = c; });
    });
    line_.second->Bind(wxEVT_COLOURPICKER_CHANGED, [this](wxColourPickerEvent& e) {
        const std::string c = hex(e.GetColour());
        edit<RectItem>([&c](RectItem& r) { r.strokeColor2 = c; });
    });
    line_.angle->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) {
        const int angle = line_.angle->GetValue();
        edit<RectItem>([angle](RectItem& r) { r.strokeAngle = angle; });
    });
    refresh();
}

int ItemBar::pixels(double fraction, bool across) const
{
    Composer& c = view_.composer();
    return (int)std::lround(fraction * (across ? c.width() : c.height()));
}

void ItemBar::refresh()
{
    reading_ = true;
    Composer& c = view_.composer();
    const TextItem* text = c.itemAs<TextItem>();
    const RectItem* rect = c.itemAs<RectItem>();
    const ImageItem* image = c.itemAs<ImageItem>();

    // Written only when it differs: the caret stays where the operator has it.
    const wxString words = text != nullptr ? utf8(text->text) : wxString();
    if (text_->GetValue() != words) text_->ChangeValue(words);
    for (wxWindow* w : {static_cast<wxWindow*>(text_), static_cast<wxWindow*>(align_), static_cast<wxWindow*>(bold_),
                        static_cast<wxWindow*>(italic_), static_cast<wxWindow*>(underline_),
                        static_cast<wxWindow*>(font_), static_cast<wxWindow*>(size_)})
        w->Enable(text != nullptr);
    const TextItem plain;
    const TextItem& t = text != nullptr ? *text : plain;
    align_->SetSelection(t.align == "center" ? 1 : t.align == "right" ? 2 : 0);
    bold_->SetValue(t.bold);
    italic_->SetValue(t.italic);
    underline_->SetValue(t.underline);
    // A family a template names shows under its own name, after the others.
    int font = -1;
    for (size_t i = 0; i < WXSIZEOF(FONTS); i++)
        if (t.fontFamily == FONTS[i]) font = (int)i;
    const wxString other = font < 0 ? utf8(t.fontFamily) : wxString();
    if (other != otherFont_)
    {
        if (!otherFont_.empty()) font_->Delete(WXSIZEOF(FONTS));
        if (!other.empty()) font_->Append(other);
        otherFont_ = other;
    }
    font_->SetSelection(font < 0 ? (int)WXSIZEOF(FONTS) : font);
    size_->SetValue(std::max(1, pixels(t.size, false)));

    const bool any = c.picked() >= 0;
    turn_->Enable(any);
    turn_->SetValue(any ? (int)std::lround(overlay::rotationOf(*c.item())) : 0);
    remove_->Enable(any);
    order_->Enable(any);

    const int fill = text != nullptr ? kindOf(text->fillKind, text->fillGradient)
                                     : rect != nullptr ? kindOf(rect->fillKind, rect->fillGradient) : (int)NONE;
    const int line = text != nullptr    ? (text->strokeWidth > 0.0 ? SOLID : NONE)
                     : image != nullptr ? (image->border > 0.0 ? SOLID : NONE)
                     : rect != nullptr  ? kindOf(rect->strokeKind, rect->strokeGradient)
                                        : (int)NONE;
    auto show = [](Paint& p, int kind, bool on, const std::string& first, const std::string& second, double angle) {
        p.kind->SetSelection(kind);
        p.kind->Enable(on);
        p.first->SetColour(colourOf(first));
        p.first->Enable(on && kind != NONE);
        p.second->SetColour(colourOf(second));
        p.second->Enable(on && kind >= LINEAR);
        p.angle->SetValue((int)std::lround(angle));
        p.angle->Enable(on && kind == LINEAR);
    };
    const RectItem box = rect != nullptr ? *rect : RectItem();
    if (text != nullptr) show(fill_, fill, true, t.color, t.fillColor2, t.fillAngle);
    else show(fill_, fill, rect != nullptr, box.fillColor, box.fillColor2, box.fillAngle);
    // A gradient goes round boxes only.
    const unsigned kinds = text != nullptr || image != nullptr ? 2 : 4;
    while (line_.kind->GetCount() > kinds) line_.kind->Delete(line_.kind->GetCount() - 1);
    if (line_.kind->GetCount() == 2 && kinds == 4)
    {
        line_.kind->Append(_("Gradient"));
        line_.kind->Append(_("Round gradient"));
    }
    if (text != nullptr) show(line_, line, true, t.strokeColor, "#000000", 0);
    else if (image != nullptr) show(line_, line, true, image->borderColor, "#000000", 0);
    else show(line_, line, rect != nullptr, box.strokeColor, box.strokeColor2, box.strokeAngle);
    width_->Enable(any && line != NONE);
    width_->SetValue(text != nullptr    ? (int)std::lround(text->strokeWidth * 100.0)
                     : image != nullptr ? pixels(image->border, true)
                     : rect != nullptr  ? pixels(rect->strokeWidth, true)
                                        : 0);
    received_->Enable(host_.haveReceived && host_.haveReceived());
    reading_ = false;
}

void ItemBar::editText()
{
    if (view_.composer().itemAs<TextItem>() == nullptr) return;
    text_->SetFocus();
    text_->SelectAll();
}

void ItemBar::itemMenu()
{
    Composer& c = view_.composer();
    if (c.picked() < 0) return;
    wxMenu menu;
    menu.Append(ID_FRONT, _("Bring to the &front"))->Enable(c.canOrder(Composer::Order::Front));
    menu.Append(ID_UP, _("Bring for&ward"))->Enable(c.canOrder(Composer::Order::Up));
    menu.Append(ID_DOWN, _("Send back&ward"))->Enable(c.canOrder(Composer::Order::Down));
    menu.Append(ID_BACK, _("Send to the &back"))->Enable(c.canOrder(Composer::Order::Back));
    menu.AppendSeparator();
    if (c.itemAs<TextItem>() != nullptr) menu.Append(ID_PLAIN, _("&Plain look again"));
    menu.Append(ID_REMOVE, _("&Remove"));
    const int id = GetPopupMenuSelectionFromUser(menu);
    switch (id)
    {
        case ID_FRONT: c.order(Composer::Order::Front); break;
        case ID_UP: c.order(Composer::Order::Up); break;
        case ID_DOWN: c.order(Composer::Order::Down); break;
        case ID_BACK: c.order(Composer::Order::Back); break;
        case ID_REMOVE: c.remove(); break;
        case ID_PLAIN:
            if (TextItem* text = c.itemAs<TextItem>())
            {
                // Its looks only: the words, place, size and turn stay.
                TextItem plain;
                plain.text = text->text;
                plain.x = text->x;
                plain.y = text->y;
                plain.size = text->size;
                plain.rotation = text->rotation;
                plain.anchor = text->anchor;
                plain.align = text->align;
                plain.lineSpacing = text->lineSpacing;
                plain.font = text->font;
                *text = plain;
            }
            break;
        default: return;
    }
    view_.changed();
}

void ItemBar::templatesMenu()
{
    std::vector<overlay::Layout> layouts = overlay::builtInTemplates();
    const size_t builtIn = layouts.size();
    for (overlay::Layout& own : overlay::templatesIn(host_.templates)) layouts.push_back(std::move(own));
    wxMenu menu;
    for (size_t i = 0; i < layouts.size() && i < 100; i++)
    {
        if (i == builtIn) menu.AppendSeparator();
        // Ours are named in the operator's language.
        wxString name = i < builtIn ? utf8(tr(layouts[i].name.c_str())) : utf8(layouts[i].name);
        name.Replace("&", "&&");
        menu.Append(ID_TEMPLATE_FIRST + (int)i, name);
    }
    menu.AppendSeparator();
    menu.Append(ID_SAVE_TEMPLATE, _("&Keep this layout as a template..."))->Enable(!view_.composer().layout().empty());
    menu.Append(ID_TEMPLATES_FOLDER, _("&Open the templates' folder"));
    const int id = GetPopupMenuSelectionFromUser(menu);
    if (id == ID_SAVE_TEMPLATE) saveAsTemplate();
    else if (id == ID_TEMPLATES_FOLDER)
    {
        wxFileName::Mkdir(utf8(host_.templates), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        wxLaunchDefaultApplication(utf8(host_.templates));
    }
    else if (id >= ID_TEMPLATE_FIRST && id < ID_TEMPLATE_FIRST + (int)layouts.size())
        useTemplate(layouts[(size_t)(id - ID_TEMPLATE_FIRST)]);
}

void ItemBar::useTemplate(const overlay::Layout& layout)
{
    if (!view_.composer().layout().empty()
        && wxMessageBox(_("Take off what is on the picture now, and put the template's on?"), _("Templates"),
                        wxYES_NO | wxICON_QUESTION, this)
               != wxYES)
        return;
    overlay::Layout used = layout;
    used.name.clear();
    view_.composer().setLayout(std::move(used));
    view_.changed();
}

void ItemBar::saveAsTemplate()
{
    wxTextEntryDialog ask(this, _("A name for the template:"), _("Keep as a template"));
    if (ask.ShowModal() != wxID_OK) return;
    overlay::Layout layout = view_.composer().layout();
    layout.name = std::string(ask.GetValue().Strip(wxString::both).utf8_str());
    if (layout.name.empty()) return;
    const wxFileName file(utf8(host_.templates), utf8(overlay::templateFileName(layout.name)));
    if (file.FileExists()
        && wxMessageBox(wxString::Format(_("There is a template called %s already. Replace it?"), utf8(layout.name)),
                        _("Keep as a template"), wxYES_NO | wxICON_QUESTION, this)
               != wxYES)
        return;
    std::string error;
    if (!overlay::saveTemplate(host_.templates, layout, error))
        wxMessageBox(wxString::Format(_("It couldn't be kept: %s."), utf8(error)), _("Keep as a template"),
                     wxOK | wxICON_WARNING, this);
}
