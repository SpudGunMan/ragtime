#ifndef RAGTIME_ITEM_BAR_H
#define RAGTIME_ITEM_BAR_H

#include <functional>
#include <string>

#include <wx/panel.h>

#include "ragtime/overlay/Composer.h"

class ComposerView;
class wxButton;
class wxChoice;
class wxColourPickerCtrl;
class wxSpinCtrl;
class wxStaticText;
class wxTextCtrl;
class wxToggleButton;

// Under the picture being arranged (ComposerView): what can be put on it, and
// the picked item's words and looks. What doesn't apply to it is greyed, so
// nothing moves about as items are picked.
class ItemBar : public wxPanel
{
public:
    // What it asks of the window. Any may be left out.
    struct Host
    {
        std::function<std::string()> pickPicture;       // a file, or "" for none
        std::function<bool()> haveReceived;             // a picture to take as the last received
        std::string templates;                          // the folder of the operator's own
    };
    ItemBar(wxWindow* parent, ComposerView& view, Host host);

    // The picked item's settings read again.
    void refresh();
    // To its words.
    void editText();
    // The order and Remove, popped up where the pointer is.
    void itemMenu();

private:
    template <typename T>
    void edit(const std::function<void(T&)>& change);
    void templatesMenu();
    void useTemplate(const ragtime::overlay::Layout& layout);
    void saveAsTemplate();
    int pixels(double fraction, bool across) const;

    ComposerView& view_;
    Host host_;
    bool reading_ = false;      // refresh() is filling the controls

    wxButton* received_ = nullptr;
    wxButton* templates_ = nullptr;
    wxTextCtrl* text_ = nullptr;
    wxChoice* align_ = nullptr;
    wxToggleButton* bold_ = nullptr;
    wxToggleButton* italic_ = nullptr;
    wxToggleButton* underline_ = nullptr;
    wxChoice* font_ = nullptr;
    wxString otherFont_;        // a family not on the list, shown last
    wxSpinCtrl* size_ = nullptr;
    wxSpinCtrl* turn_ = nullptr;
    wxButton* order_ = nullptr;
    wxButton* remove_ = nullptr;
    // A fill's or an outline's: its kind, two colours and a gradient's angle.
    struct Paint
    {
        wxChoice* kind = nullptr;
        wxColourPickerCtrl* first = nullptr;
        wxColourPickerCtrl* second = nullptr;
        wxSpinCtrl* angle = nullptr;
    };
    Paint fill_;
    Paint line_;
    wxStaticText* widthLabel_ = nullptr;
    wxSpinCtrl* width_ = nullptr;
};

#endif
