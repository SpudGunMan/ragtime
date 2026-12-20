#ifndef RAGTIME_DROP_MENU_H
#define RAGTIME_DROP_MENU_H

#include <wx/gdicmn.h>
#include <wx/menu.h>
#include <wx/window.h>

// A button's menu, dropped from under the button: the id picked, or
// wxID_NONE.
//
// It is popped from the button's parent, never from the button. wxGTK
// under Wayland places a menu given a position relative to the widget's
// own GDK window, and a button has none, so the position was taken from
// the parent window's corner and the menu opened somewhere else (Spud's
// PR #290). The parent is a panel, which has a window of its own, and
// the button's rect is in its coordinates; X11, Windows and the Mac
// place it the same either way.
inline int dropMenu(wxWindow* button, wxMenu& menu)
{
    wxWindow* parent = button->GetParent();
    if (parent == nullptr) return button->GetPopupMenuSelectionFromUser(menu, wxDefaultPosition);
    const wxRect r = button->GetRect();
    return parent->GetPopupMenuSelectionFromUser(menu, wxPoint(r.GetLeft(), r.GetTop() + r.GetHeight()));
}

#endif
