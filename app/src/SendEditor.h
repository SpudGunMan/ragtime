#ifndef RAGTIME_SEND_EDITOR_H
#define RAGTIME_SEND_EDITOR_H

#include <string>
#include <vector>

#include <wx/dialog.h>
#include <wx/image.h>
#include <wx/timer.h>

#include "PictureDialog.h"
#include "ragtime/picture/Picture.h"
#include "ragtime/picture/Sends.h"

class PictureView;
class wxButton;
class wxChoice;
class wxSpinCtrl;
class wxStaticText;
class wxTextCtrl;

// What a Send window needs from the station.
struct SendEditorContext
{
    std::string callsign;               // ours: the budget's, and {mycall}
    std::string locator;                // {grid}
    std::vector<PictureGear> gears;     // on D2G, the gear in effect first
};

// New Send... and Edit...: a picture to code ahead of time, the most
// airtime it is made for in a gear, the codec, the text painted on it and
// the caption sent with it. Add to Sends (or Save) leaves the Send and the
// picture as it is to be coded (shrunk, its text painted in) for the
// maker; nothing is coded here.
class SendEditor : public wxDialog
{
public:
    // A new Send from the picture at path (UTF-8; empty asks for one).
    SendEditor(wxWindow* parent, const SendEditorContext& context, const std::string& path);
    // A Send to change: the picture is read again from where it was
    // picked, else taken from base (the picture with no text) or, last,
    // from made (the picture as coded, its text fixed).
    SendEditor(wxWindow* parent, const SendEditorContext& context, const ragtime::picture::Send& send,
               const wxImage& base, const wxImage& made);

    // After OK.
    const ragtime::picture::Send& send() const { return send_; }
    // The picture to code, made anew when anything on it changed; empty
    // when it stays as it was.
    const wxImage& picture() const { return painted_; }
    // And the same with no text on it.
    const wxImage& base() const { return base_; }
    // Something it is made from changed, so it is made again.
    bool remake() const { return remake_; }

    // False if a new Send's picture couldn't be read (or none was picked):
    // the window shouldn't be shown.
    bool ready() const { return !picked_.empty(); }

private:
    void build(bool editing);
    bool pick();
    bool load(const std::string& path);
    void later();
    void refresh();
    // The picture shrunk to the side asked for, its text painted in.
    wxImage paint() const;
    uint64_t budget() const;
    const PictureGear* gear() const;
    std::string filledText() const;
    bool accept();

    SendEditorContext context_;
    ragtime::picture::Send send_;
    ragtime::picture::Send was_;
    bool editing_ = false;
    bool remake_ = false;
    std::string path_;
    ragtime::picture::Image picked_;    // as read, the way up
    ragtime::picture::Image shrunk_;
    int shrunkSide_ = 0;
    bool textFixed_ = false;            // the picture has its text in it already
    wxImage painted_;
    wxImage base_;

    PictureView* view_ = nullptr;
    wxTextCtrl* name_ = nullptr;
    wxStaticText* file_ = nullptr;
    wxButton* open_ = nullptr;
    wxSpinCtrl* side_ = nullptr;
    wxSpinCtrl* seconds_ = nullptr;
    wxChoice* gears_ = nullptr;
    wxChoice* codec_ = nullptr;
    wxTextCtrl* text_ = nullptr;
    wxTextCtrl* caption_ = nullptr;
    wxStaticText* sum_ = nullptr;
    wxButton* ok_ = nullptr;
    wxTimer timer_;
};

#endif
