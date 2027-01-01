#ifndef RAGTIME_COMPOSER_VIEW_H
#define RAGTIME_COMPOSER_VIEW_H

#include <functional>
#include <memory>
#include <string>

#include <wx/graphics.h>
#include <wx/panel.h>
#include <wx/string.h>

#include "ragtime/overlay/Composer.h"
#include "ragtime/picture/Picture.h"

// A picture with what is laid over it, as it will be sent, to arrange by
// hand: a click picks an item, a drag moves it, its corners size it, the
// round grip turns it (Shift keeps a box's shape and turns by 15 degrees).
// The arrows nudge it, + and - size it, [ and ] turn it, Delete takes it off.
// The moving about is overlay::Composer's; this draws it and hears the mouse
// and the keys.
class ComposerView : public wxPanel
{
public:
    ComposerView(wxWindow* parent, const wxSize& minSize, std::shared_ptr<ragtime::overlay::Painter> painter);

    // The picture it lies on, or an empty one, for the note to show.
    void setBase(const ragtime::picture::Image& base);
    const ragtime::picture::Image& base() const { return base_; }
    void setNote(const wxString& note);

    ragtime::overlay::Composer& composer() { return composer_; }
    // The picture with all on it.
    ragtime::picture::Image painted() { return composer_.paint(base_); }
    // The layout was changed from outside: drawn again, and told.
    void changed();
    // Something else was picked from outside: drawn again, and told.
    void pickedAnother();

    // What is on the picture changed; what is picked did, or how it is; a
    // right click on an item, now picked; a double click on one.
    std::function<void()> onChange, onPick, onMenu, onOpen;

private:
    double scale() const;           // screen pixels to one of the picture's
    wxPoint2DDouble corner() const; // the picture's top left on the screen
    ragtime::overlay::Point toPicture(const wxPoint& at) const;
    wxPoint2DDouble toScreen(const ragtime::overlay::Point& at) const;
    double grip() const;            // a grip's side, in the picture's pixels
    void paint();
    void pointer(const wxPoint& at);
    bool key(wxKeyEvent& event);

    std::shared_ptr<ragtime::overlay::Painter> painter_;
    ragtime::overlay::Composer composer_;
    ragtime::picture::Image base_;
    wxGraphicsBitmap bitmap_;
    bool stale_ = true;             // bitmap_ is from before a change
    wxString note_;
};

#endif
