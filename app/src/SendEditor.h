#ifndef RAGTIME_SEND_EDITOR_H
#define RAGTIME_SEND_EDITOR_H

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <wx/dialog.h>
#include <wx/image.h>
#include <wx/timer.h>

#include "PictureDialog.h"
#include "ragtime/overlay/Paint.h"
#include "ragtime/picture/Picture.h"
#include "ragtime/picture/Sends.h"

class ComposerView;
class ItemBar;
class wxButton;
class wxChoice;
class wxSpinCtrl;
class wxStaticText;
class wxBoxSizer;
class wxTextCtrl;

// What a Send window needs from the station.
struct SendEditorContext
{
    std::string callsign;               // ours: the budget's, and {mycall}
    std::string locator;                // {grid}
    std::vector<PictureGear> gears;     // on D2G, the gear in effect first
    // The file of the picture last received, or "" for none: what a layout's
    // "last received" shows.
    std::string lastReceived;
    std::string templates;              // the folder of the operator's own
};

// New Send... and Edit...: a picture to code ahead of time, cropped and with
// text, boxes and smaller pictures laid over it (ComposerView, ItemBar), the
// most airtime it is made for in a gear, the codec, and the caption sent with
// it. Add to Sends (or Save) leaves the Send and the picture as it is to be
// coded (cropped, shrunk, its layout painted on) for the maker; nothing is
// coded here.
class SendEditor : public wxDialog
{
public:
    // A new Send from the picture at path (UTF-8; empty asks for one).
    SendEditor(wxWindow* parent, const SendEditorContext& context, const std::string& path);
    // A Send to change: the picture is read again from where it was
    // picked, else taken from base (the picture with nothing on it) or,
    // last, from made (the picture as coded).
    SendEditor(wxWindow* parent, const SendEditorContext& context, const ragtime::picture::Send& send,
               const wxImage& base, const wxImage& made);

    // After OK.
    const ragtime::picture::Send& send() const { return send_; }
    // The picture to code, made anew when anything on it changed; empty
    // when it stays as it was.
    const wxImage& picture() const { return painted_; }
    // And the same with nothing on it.
    const wxImage& base() const { return base_; }
    // Something it is made from changed, so it is made again.
    bool remake() const { return remake_; }

    // False if a new Send's picture couldn't be read (or none was picked):
    // the window shouldn't be shown.
    bool ready() const { return !picked_.empty(); }

    ComposerView& view() { return *view_; }

private:
    void build(bool editing);
    std::string askPicture(const wxString& title, const std::string& folder);
    bool pick();
    bool load(const std::string& path);
    void setPicked(ragtime::picture::Image image, const std::string& path, const wxString& label);
    void showFile();
    void cropIt();
    void later();
    void refresh();
    // The picture cropped and shrunk again, if either changed.
    void shrink();
    // A line for the bottom of the picture, from a Send of before there were
    // layouts, as a layout.
    ragtime::overlay::Layout lineAlong(const std::string& text);
    uint64_t budget() const;
    const PictureGear* gear() const;
    std::shared_ptr<const ragtime::picture::Image> inset(const std::string& source);
    bool accept();

    SendEditorContext context_;
    ragtime::picture::Send send_;
    ragtime::picture::Send was_;
    wxImage made_;
    bool editing_ = false;
    bool remake_ = false;
    std::string path_;
    wxString fileLabel_;
    ragtime::picture::Image picked_;    // as read, the way up
    ragtime::picture::Part crop_;       // the part of it that goes
    bool kept_ = false;                 // it is the Send's own, the one picked being gone
    ragtime::picture::Image shrunk_;
    int shrunkSide_ = 0;
    ragtime::picture::Part shrunkCrop_;
    wxImage painted_;
    wxImage base_;
    // The pictures laid on it, read once: nullptr for one that can't be.
    std::map<std::string, std::shared_ptr<const ragtime::picture::Image>> insets_;
    std::shared_ptr<ragtime::overlay::Painter> painter_;

    wxBoxSizer* right_ = nullptr;
    ComposerView* view_ = nullptr;
    ItemBar* items_ = nullptr;
    wxTextCtrl* name_ = nullptr;
    wxStaticText* file_ = nullptr;
    wxButton* open_ = nullptr;
    wxButton* cropButton_ = nullptr;
    wxSpinCtrl* side_ = nullptr;
    wxSpinCtrl* seconds_ = nullptr;
    wxChoice* gears_ = nullptr;
    wxChoice* codec_ = nullptr;
    wxTextCtrl* caption_ = nullptr;
    wxStaticText* note_ = nullptr;
    wxStaticText* sum_ = nullptr;
    wxButton* ok_ = nullptr;
    wxTimer timer_;
};

#endif
