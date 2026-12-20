#ifndef RAGTIME_SENDS_FRAME_H
#define RAGTIME_SENDS_FRAME_H

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <wx/bitmap.h>
#include <wx/frame.h>
#include <wx/image.h>
#include <wx/timer.h>

#include "PictureDialog.h"
#include "Pictures.h"
#include "SendEditor.h"
#include "ragtime/picture/Sends.h"

class PictureView;
class SendCards;
class SendMaker;
class wxButton;
class wxChoice;
class wxGauge;
class wxListBox;
class wxSearchCtrl;
class wxStaticText;
class wxToggleButton;

// What the Sends window asks of the main window.
struct SendsHost
{
    std::function<SendEditorContext()> context;     // our call, locator, and the gears on D2G
    std::function<std::string()> peer;              // the station in session now, or ""
    std::function<std::string()> sentFolder;        // where pictures sent are kept
    // A Send, or a picture sent before, to go: the picture window opens
    // with it, on D2G or to the station in session.
    std::function<void(const std::string& id, bool broadcast)> sendSend;
    std::function<void(const std::string& path, bool broadcast)> sendSent;
    std::function<void(const std::string& path)> keepSent;
    std::function<void(const std::string& path)> viewSent;
    std::function<void()> newSend;
    std::function<void(const std::string& id)> editSend;
};

// Sends... (File menu, Ctrl+Shift+S, and the picture button's menu): every
// Send on three shelves, Ready, Being made and Sent (the pictures sent
// before, from sentPicturesDir), as cards with how long each takes in the
// gear picked, a pane with the one picked and what can be done with it,
// and the queue's progress along the bottom with Pause. A window of its
// own, not modal; the main window keeps one.
class SendsFrame : public wxFrame
{
public:
    enum Shelf
    {
        READY = 0,
        MAKING = 1,
        SENT = 2
    };

    SendsFrame(wxWindow* parent, SendMaker& maker, SendsHost host, bool onTop);
    ~SendsFrame() override;

    // The maker's list changed, or the session did: shown again.
    void refresh();
    // The queue got on: the bar along the bottom, and the preview if the
    // one being made is picked.
    void progress();
    // A shelf, and a Send on it, picked.
    void show(Shelf shelf, const std::string& key = std::string());

    // One card on a shelf (the cards' own widget draws them).
    struct Card;

private:
    void fill();
    void pickCard(int index);
    void showDetail();
    void cardMenu(int index);
    void act(int action);
    void readSent();
    const PictureGear* timesGear() const;
    std::string keyPicked() const;

    SendMaker& maker_;
    SendsHost host_;
    Shelf shelf_ = READY;
    std::string wantKey_;                           // picked at the next fill
    std::vector<PictureGear> gears_;
    std::vector<ragtime::picture::SentPicture> sent_;
    std::map<std::string, wxImage> sentThumbs_;     // by path, decoded
    PictureReader reader_;
    wxTimer readTimer_;

    wxButton* newSend_ = nullptr;
    wxChoice* times_ = nullptr;
    wxSearchCtrl* search_ = nullptr;
    wxListBox* shelves_ = nullptr;
    SendCards* cards_ = nullptr;
    PictureView* view_ = nullptr;
    wxStaticText* title_ = nullptr;
    wxStaticText* details_ = nullptr;
    wxBoxSizer* actions_ = nullptr;
    wxWindow* side_ = nullptr;
    wxStaticText* making_ = nullptr;
    wxGauge* gauge_ = nullptr;
    wxToggleButton* pause_ = nullptr;
};

#endif
