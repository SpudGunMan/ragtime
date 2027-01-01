// Sends: pictures coded ahead of time and kept, ready to go (Jeff,
// 2026-12-19, after Andrew's ask: Cool-chic takes minutes on a slow
// computer), and pictures sent before, to go again. The main window's part:
// the picture button's menu, the Sends window and the New Send window, and
// a Send into the picture window to go, cut short to fit if it must be.
// The store is picture/Sends.h; the queue that makes them is SendMaker.

#include "MainFrame.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <wx/datetime.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/textdlg.h>

#include "BroadcastPage.h"
#include "HostConnection.h"
#include "Language.h"
#include "PictureDialog.h"
#include "Pictures.h"
#include "RigControl.h"
#include "SendEditor.h"
#include "SendMaker.h"
#include "SendsFrame.h"
#include "SessionPage.h"
#include "StationList.h"
#include "ragtime/files/SessionFiles.h"
#include "ragtime/gearbox/Gearbox.h"
#include "ragtime/image/Codec.h"
#include "ragtime/picture/Sends.h"
#include "ragtime/radio/Bands.h"

using namespace ragtime;

namespace
{

wxString utf8(const std::string& text)
{
    return wxString::FromUTF8(text);
}

bool readBytes(const std::string& path, std::vector<uint8_t>& out)
{
    std::ifstream in(files::pathFromUtf8(path), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !in.bad() && !out.empty();
}

// How many Sends, and pictures sent, the picture button's menu lists.
constexpr size_t MENU_SENDS = 12;
constexpr size_t MENU_SENT = 10;

enum
{
    ID_PM_NEW_PICTURE = wxID_HIGHEST + 7000,
    ID_PM_NEW_SEND,
    ID_PM_SENDS,
    ID_PM_SEND_FIRST,                   // a Send each, from here
    ID_PM_SENT_FIRST = ID_PM_SEND_FIRST + 100,
    ID_PA_BROADCAST = ID_PM_SENT_FIRST + 100,
    ID_PA_PEER,
    ID_PA_KEEP
};

} // namespace

void MainFrame::startSends()
{
    sendMaker_ = std::make_unique<SendMaker>(sendsDir());
    sendMaker_->onChanged = [this]() {
        if (sendsFrame_) sendsFrame_->refresh();
    };
    sendMaker_->onProgress = [this]() {
        if (sendsFrame_) sendsFrame_->progress();
    };
    broadcast_->onPictureMenu([this](wxWindow* under) { pictureMenu(true, under); });
    sessionPage_->onPictureMenu([this](wxWindow* under) { pictureMenu(false, under); });
    sessionPage_->onOurPictureMenu([this](wxMenu& menu, const std::string& path) { appendPictureAgain(menu, path); });
}

void MainFrame::stopSends()
{
    if (sendMaker_)
    {
        sendMaker_->onChanged = nullptr;
        sendMaker_->onProgress = nullptr;
    }
    if (sendsFrame_)
    {
        sendsFrame_->Destroy();
        sendsFrame_ = nullptr;
    }
    sendMaker_.reset();
}

SendEditorContext MainFrame::sendContext() const
{
    SendEditorContext context;
    context.callsign = prefs_.callsign;
    context.locator = prefs_.locator;
    context.gears = pictureGears(true, "", HostConnection::nowMs());
    context.templates = sendTemplatesDir();
    // The newest picture saved from the air that is still there.
    const std::deque<files::FinishedFile>& finished = history_.entries();
    for (auto it = finished.rbegin(); it != finished.rend() && context.lastReceived.empty(); ++it)
        if (!it->outgoing && it->picture && it->result == files::FinishedFile::Result::Saved && isAirPicture(it->path))
            context.lastReceived = it->path;
    return context;
}

picture::CaptionFields MainFrame::captionFields(bool broadcast) const
{
    picture::CaptionFields fields;
    fields.mycall = prefs_.callsign;
    fields.grid = prefs_.locator;
    fields.theircall = broadcast ? (stationList_ ? stationList_->selected() : std::string()) : session_.peer();
    const uint64_t now = HostConnection::nowMs();
    if (!fields.theircall.empty())
    {
        std::optional<broadcast::PathReport> path = stations_.pathFrom(fields.theircall, now, picture::PATH_WINDOW_MS);
        if (path)
        {
            const long dB = std::lround(path->dB);
            fields.snr = (dB > 0 ? "+" : "") + std::to_string(dB);
        }
    }
    const wxDateTime utc = wxDateTime::Now().ToUTC();
    fields.utc = std::string(utc.Format("%H%M").utf8_str());
    fields.date = std::string(utc.Format("%Y-%m-%d").utf8_str());
    if (rig_)
    {
        if (std::optional<uint64_t> hz = rig_->dialHz()) fields.band = radio::bandOf(*hz);
    }
    return fields;
}

void MainFrame::pictureMenu(bool broadcast, wxWindow* under)
{
    if (!sendMaker_ || under == nullptr) return;
    using Phase = session::SessionChat::Phase;
    const bool canSend = broadcast ? !prefs_.callsign.empty() : session_.phase() == Phase::Connected;
    std::vector<PictureGear> gears = pictureGears(broadcast, broadcast ? std::string() : session_.peer(),
                                                  HostConnection::nowMs());
    wxMenu menu;
    menu.Append(ID_PM_NEW_PICTURE, _("&New picture..."))->Enable(canSend);
    menu.AppendSeparator();

    // The Sends ready, each with how it goes in the gear it would go in.
    std::vector<std::string> ids;
    size_t making = 0;
    for (auto it = sendMaker_->sends().rbegin(); it != sendMaker_->sends().rend(); ++it)
    {
        if (it->ready()) ids.push_back(it->id);
        else if (it->waiting()) making++;
    }
    if (ids.size() > MENU_SENDS) ids.resize(MENU_SENDS);
    const wxString gearWords = gears.empty() ? wxString() : utf8(gears.front().words);
    menu.Append(wxID_ANY, gearWords.empty() ? wxString(_("Ready to send"))
                                            : wxString::Format(_("Ready to send in %s"), gearWords))
        ->Enable(false);
    if (ids.empty()) menu.Append(wxID_ANY, _("    No Sends yet"))->Enable(false);
    for (size_t i = 0; i < ids.size(); i++)
    {
        const picture::Send* s = sendMaker_->find(ids[i]);
        if (s == nullptr) continue;
        wxString label = utf8(s->name);
        if (!gears.empty())
        {
            std::vector<uint8_t> stream;
            sendMaker_->stream(s->id, stream);
            SendFit fit = fitSend(stream, s->file, prefs_.callsign, gears.front().mode, s->seconds, broadcast);
            label += wxString::FromUTF8(" \xc2\xb7 ") + fitWords(fit);
        }
        label.Replace("&", "&&");
        menu.Append(ID_PM_SEND_FIRST + (int)i, label)->Enable(canSend);
        const std::string id = s->id;
        menu.Bind(wxEVT_MENU, [this, id, broadcast](wxCommandEvent&) { CallAfter([=]() { sendSend(id, broadcast); }); },
                  ID_PM_SEND_FIRST + (int)i);
    }
    if (making > 0)
    {
        const std::string& now = sendMaker_->making();
        const picture::Send* s = now.empty() ? nullptr : sendMaker_->find(now);
        wxString label = s != nullptr
                             ? wxString::Format(_("%s: being made, %d%%"), utf8(s->name),
                                                (int)std::floor(sendMaker_->progress() * 100.0))
                             : wxString(_("Sends waiting to be made"));
        if (making > 1) label += wxString::Format(wxPLURAL(" (and %d more)", " (and %d more)", (int)making - 1), (int)making - 1);
        menu.Append(wxID_ANY, label)->Enable(false);
    }
    menu.AppendSeparator();

    // The pictures sent before.
    auto* again = new wxMenu;
    std::vector<picture::SentPicture> sent = picture::sentPictures(sentPicturesDir(), MENU_SENT);
    for (size_t i = 0; i < sent.size(); i++)
    {
        wxDateTime when((wxLongLong)(long long)sent[i].sentMs);
        wxString label = utf8(sent[i].name) + wxString::FromUTF8(" \xc2\xb7 ") + when.Format("%b %d %H:%M");
        label.Replace("&", "&&");
        again->Append(ID_PM_SENT_FIRST + (int)i, label)->Enable(canSend);
        const std::string path = sent[i].path;
        again->Bind(wxEVT_MENU, [this, path, broadcast](wxCommandEvent&) {
            CallAfter([=]() { sendSentPicture(path, broadcast); });
        }, ID_PM_SENT_FIRST + (int)i);
    }
    if (sent.empty()) again->Append(wxID_ANY, _("None yet"))->Enable(false);
    menu.AppendSubMenu(again, _("Send one &again"));
    menu.Append(ID_PM_NEW_SEND, _("New Send..."));
    menu.Append(ID_PM_SENDS, _("&Sends...\tCtrl+Shift+S"));
    menu.Bind(wxEVT_MENU, [this, broadcast](wxCommandEvent&) { CallAfter([=]() { sendPicture(broadcast); }); },
              ID_PM_NEW_PICTURE);
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { CallAfter([this]() { newSend(); }); }, ID_PM_NEW_SEND);
    menu.Bind(wxEVT_MENU, [this](wxCommandEvent&) { CallAfter([this]() { showSends(); }); }, ID_PM_SENDS);
    // Dropped from under the button.
    wxWindow* page = under->GetParent();
    const wxRect r = under->GetRect();
    page->PopupMenu(&menu, wxPoint(r.GetLeft(), r.GetBottom()));
}

SendsHost MainFrame::sendsHost()
{
    SendsHost host;
    host.context = [this]() { return sendContext(); };
    host.peer = [this]() {
        return session_.phase() == session::SessionChat::Phase::Connected ? session_.peer() : std::string();
    };
    host.sentFolder = []() { return sentPicturesDir(); };
    host.sendSend = [this](const std::string& id, bool broadcast) { sendSend(id, broadcast); };
    host.sendSent = [this](const std::string& path, bool broadcast) { sendSentPicture(path, broadcast); };
    host.keepSent = [this](const std::string& path) { keepAsSend(path); };
    host.viewSent = [this](const std::string& path) { viewPictureFile(path, wxFileName(utf8(path)).GetFullName()); };
    host.newSend = [this]() { newSend(); };
    host.editSend = [this](const std::string& id) { editSend(id); };
    return host;
}

void MainFrame::showSends(int shelf, const std::string& pick)
{
    if (!sendMaker_) return;
    if (!sendsFrame_)
    {
        sendsFrame_ = new SendsFrame(this, *sendMaker_, sendsHost(), toolsOnTop_);
        sendsFrame_->Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
            sendsFrame_ = nullptr;
            e.Skip();
        });
    }
    if (shelf >= 0) sendsFrame_->show((SendsFrame::Shelf)shelf, pick);
    sendsFrame_->Show();
    sendsFrame_->Iconize(false);
    sendsFrame_->Raise();
}

void MainFrame::newSend(const std::string& path)
{
    if (!sendMaker_) return;
    const wxString title = _("New Send");
    if (prefs_.callsign.empty())
    {
        showSettings();
        return;
    }
    if (!ragtime::image::available())
    {
        wxMessageBox(_("This Ragtime was built without pictures."), title, wxOK | wxICON_INFORMATION, this);
        return;
    }
    wxWindow* parent = sendsFrame_ ? static_cast<wxWindow*>(sendsFrame_) : static_cast<wxWindow*>(this);
    SendEditor editor(parent, sendContext(), path);
    if (!editor.ready() || editor.ShowModal() != wxID_OK) return;
    picture::Send send = editor.send();
    std::string error;
    if (!sendMaker_->add(send, editor.picture(), editor.base(), error))
    {
        wxMessageBox(wxString::Format(_("The Send couldn't be kept: %s."), utf8(error)), title, wxOK | wxICON_WARNING,
                     parent);
        return;
    }
    // Where it can be watched being made, or ready (JPEG 2000 is made at
    // once).
    const picture::Send* made = sendMaker_->find(send.id);
    showSends(made != nullptr && made->ready() ? SendsFrame::READY : SendsFrame::MAKING, send.id);
}

void MainFrame::editSend(const std::string& id)
{
    if (!sendMaker_) return;
    const picture::Send* s = sendMaker_->find(id);
    if (s == nullptr) return;
    wxWindow* parent = sendsFrame_ ? static_cast<wxWindow*>(sendsFrame_) : static_cast<wxWindow*>(this);
    SendEditor editor(parent, sendContext(), *s, sendMaker_->base(id), sendMaker_->picture(id));
    if (!editor.ready() || editor.ShowModal() != wxID_OK) return;
    std::string error;
    if (!sendMaker_->update(editor.send(), editor.remake(), editor.picture(), editor.base(), error))
    {
        wxMessageBox(wxString::Format(_("The Send couldn't be saved: %s."), utf8(error)), _("Edit Send"),
                     wxOK | wxICON_WARNING, parent);
        return;
    }
    const picture::Send* made = sendMaker_->find(id);
    if (editor.remake()) showSends(made != nullptr && made->ready() ? SendsFrame::READY : SendsFrame::MAKING, id);
}

void MainFrame::sendSend(const std::string& id, bool broadcast)
{
    if (!sendMaker_) return;
    const picture::Send* s = sendMaker_->find(id);
    if (s == nullptr) return;
    PreparedPicture ahead;
    if (!sendMaker_->stream(id, ahead.bytes))
    {
        wxMessageBox(wxString::Format(_("%s isn't made yet."), utf8(s->name)), _("Sends"), wxOK | wxICON_INFORMATION,
                     this);
        return;
    }
    ahead.name = s->file;
    ahead.title = utf8(s->name);
    ahead.sendId = s->id;
    ahead.seconds = s->seconds;
    ahead.caption = picture::fillCaption(s->caption, captionFields(broadcast));
    sendPrepared(ahead, broadcast);
}

void MainFrame::sendSentPicture(const std::string& path, bool broadcast)
{
    PreparedPicture ahead;
    if (!readBytes(path, ahead.bytes))
    {
        wxMessageBox(wxString::Format(_("%s is gone."), utf8(path)), _("Send again"), wxOK | wxICON_INFORMATION, this);
        return;
    }
    ahead.name = std::string(wxFileName(utf8(path)).GetFullName().utf8_str());
    ahead.title = utf8(ahead.name);
    sendPrepared(ahead, broadcast);
}

void MainFrame::sendPrepared(const PreparedPicture& ahead, bool broadcast)
{
    if (prefs_.callsign.empty())
    {
        showSettings();
        return;
    }
    const wxString title = broadcast ? _("Broadcast a picture") : _("Send a picture");
    // One picture at a time: the one being made comes forward.
    if (pictureDialog_)
    {
        wxMessageBox(_("Another picture is in the picture window: send it or close it first."), title,
                     wxOK | wxICON_INFORMATION, this);
        pictureDialog_->Iconize(false);
        pictureDialog_->Raise();
        return;
    }
    if (!ragtime::image::available())
    {
        wxMessageBox(_("This Ragtime was built without pictures."), title, wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!broadcast && session_.phase() != session::SessionChat::Phase::Connected)
    {
        wxMessageBox(_("Pictures to one station go in a session: call it first."), title, wxOK | wxICON_INFORMATION,
                     this);
        return;
    }
    PictureTarget target;
    target.broadcast = broadcast;
    target.callsign = prefs_.callsign;
    if (!broadcast) target.peer = session_.peer();
    target.gears = pictureGears(broadcast, target.peer, HostConnection::nowMs());
    pictureDialog_ = new PictureDialog(
        this, target, ahead, toolsOnTop_, [this, target](PictureDialog& dialog) { sendCodedPicture(target, dialog); },
        [this]() { pictureDialog_ = nullptr; });
    if (!ahead.sendId.empty())
    {
        const std::string id = ahead.sendId;
        pictureDialog_->onRemake = [this, id](int seconds, const PictureGear& gear) {
            if (!sendMaker_) return;
            const picture::Send* s = sendMaker_->find(id);
            if (s == nullptr) return;
            const uint64_t budget = picture::broadcastBytesFor(seconds, s->file, prefs_.callsign, gear.mode);
            std::string newId, error;
            if (budget == 0 || !sendMaker_->copy(id, seconds, gear.mode.name, gear.words, budget, newId, error))
                wxMessageBox(utf8(error.empty() ? tr("too slow") : error), _("Make it again"), wxOK | wxICON_WARNING, this);
        };
    }
    pictureDialog_->Show();
}

void MainFrame::sendCaption(bool broadcast, const std::string& caption)
{
    if (caption.empty()) return;
    if (broadcast)
    {
        sendTyped(caption);
        return;
    }
    if (session_.phase() != session::SessionChat::Phase::Connected) return;
    if (session_.send(caption, HostConnection::nowMs()) == 0) return;
    host_->flush();
    refreshSession();
}

void MainFrame::keepAsSend(const std::string& path)
{
    if (!sendMaker_) return;
    std::vector<uint8_t> stream;
    if (!readBytes(path, stream))
    {
        wxMessageBox(wxString::Format(_("%s is gone."), utf8(path)), _("Keep as a Send"), wxOK | wxICON_INFORMATION,
                     this);
        return;
    }
    wxWindow* parent = sendsFrame_ ? static_cast<wxWindow*>(sendsFrame_) : static_cast<wxWindow*>(this);
    wxTextEntryDialog ask(parent, _("A name for it on the Ready shelf and in the picture button's menu:"),
                          _("Keep as a Send"), wxFileName(utf8(path)).GetName());
    if (ask.ShowModal() != wxID_OK) return;
    std::string name = std::string(ask.GetValue().Strip(wxString::both).utf8_str());
    if (name.empty()) return;
    std::string id, error;
    if (!sendMaker_->keep(name, stream, path, id, error))
    {
        wxMessageBox(wxString::Format(_("It couldn't be kept: %s."), utf8(error)), _("Keep as a Send"),
                     wxOK | wxICON_WARNING, parent);
        return;
    }
    showSends(SendsFrame::READY, id);
}

void MainFrame::appendPictureAgain(wxMenu& menu, const std::string& path)
{
    if (path.empty() || !wxFileName::FileExists(utf8(path))) return;
    const bool connected = session_.phase() == session::SessionChat::Phase::Connected;
    auto* again = new wxMenu;
    again->Append(ID_PA_BROADCAST, _("&Broadcast to D2G..."))->Enable(!prefs_.callsign.empty());
    again->Append(ID_PA_PEER, connected ? wxString::Format(_("Send to %s..."), utf8(session_.peer()))
                                        : wxString(_("Send in a session (call first)")))
        ->Enable(connected);
    menu.AppendSeparator();
    menu.AppendSubMenu(again, _("Send a&gain"));
    menu.Append(ID_PA_KEEP, _("Keep as a Send..."));
    again->Bind(wxEVT_MENU, [this, path](wxCommandEvent&) { CallAfter([=]() { sendSentPicture(path, true); }); },
                ID_PA_BROADCAST);
    again->Bind(wxEVT_MENU, [this, path](wxCommandEvent&) { CallAfter([=]() { sendSentPicture(path, false); }); },
                ID_PA_PEER);
    menu.Bind(wxEVT_MENU, [this, path](wxCommandEvent&) { CallAfter([=]() { keepAsSend(path); }); }, ID_PA_KEEP);
}
