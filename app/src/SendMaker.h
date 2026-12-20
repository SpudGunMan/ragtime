#ifndef RAGTIME_SEND_MAKER_H
#define RAGTIME_SEND_MAKER_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <wx/event.h>
#include <wx/image.h>
#include <wx/string.h>
#include <wx/timer.h>

#include "ragtime/link/Data2GLink.h"
#include "ragtime/picture/Picture.h"
#include "ragtime/picture/Sends.h"

// Sends (picture/Sends.h): pictures coded ahead of time and kept, ready to
// go (Jeff, 2026-12-19, after Andrew's ask). The maker keeps the list and
// makes the queued ones on a thread of its own, one at a time, the oldest
// first, so a Cool-chic fit's minutes pass while the operator chats. It
// lives as long as the main window; the Sends window and the picture
// button's menu read it.
class SendMaker : public wxEvtHandler
{
public:
    explicit SendMaker(const std::string& root);
    ~SendMaker() override;

    ragtime::picture::SendStore& store() { return store_; }
    // Every Send, the oldest first, as last read.
    const std::vector<ragtime::picture::Send>& sends() const { return sends_; }
    const ragtime::picture::Send* find(const std::string& id) const;

    // A new Send: its folder, the picture as it is to be coded (shrunk,
    // its text painted in), queued, and the queue started. False, with
    // why, if it couldn't be kept.
    // base is the picture shrunk with no text, kept for Edit... when the
    // picture picked is gone.
    bool add(ragtime::picture::Send& send, const wxImage& picture, const wxImage& base, std::string& error);
    // A Send changed: saved, and made again if remake (its picture given
    // anew when it changed, else the one it has).
    bool update(ragtime::picture::Send send, bool remake, const wxImage& picture, const wxImage& base,
                std::string& error);
    // A copy, made again for other settings (another gear, more or less
    // time): its picture is the same. The new one's id in newId.
    bool copy(const std::string& id, int seconds, const std::string& mode, const std::string& gear,
              uint64_t budget, std::string& newId, std::string& error);
    // A stream already made (a picture sent before), kept as a Send ready
    // to go, with its thumbnail from the stream.
    bool keep(const std::string& name, const std::vector<uint8_t>& stream, const std::string& source,
              std::string& newId, std::string& error);
    // Gone, folder and all; stopped first if it is being made.
    void remove(const std::string& id);
    // A Send that failed, queued again.
    void retry(const std::string& id);
    // Its stream, as made.
    bool stream(const std::string& id, std::vector<uint8_t>& out) const;
    // Its thumbnail (or the picture it will be made from), empty if none.
    wxImage thumb(const std::string& id) const;
    // The picture it is made from (picture.png), or empty; and that
    // picture with no text on it (base.png), or empty.
    wxImage picture(const std::string& id) const;
    wxImage base(const std::string& id) const;

    // The queue held, or going again (Pause in the Sends window).
    void setPaused(bool paused);
    bool paused() const { return paused_; }

    // The Send being made now ("" for none), how far (0 to 1), and the
    // seconds it has been going.
    const std::string& making() const { return makingId_; }
    double progress() const;
    double elapsedSeconds() const;
    // The fit's latest picture, once each: empty when nothing new.
    wxImage takePreview();

    // Told when the list or a Send's state changes, and as the one being
    // made gets on (every half second or so).
    std::function<void()> onChanged;
    std::function<void()> onProgress;

private:
    struct Job
    {
        std::string id;
        std::thread thread;
        std::atomic<bool> cancel{false};
        std::atomic<bool> finished{false};
        std::atomic<double> done{0.0};
        std::mutex lock;                        // over the rest
        ragtime::picture::Image preview;        // Cool-chic's latest, while it fits
        bool fresh = false;
        bool ok = false;
        std::vector<uint8_t> stream;
        ragtime::picture::Image decoded;        // the stream, decoded: for the thumbnail
        std::string error;
        uint64_t startMs = 0;
    };

    void reload();
    void changed();
    // The next queued Send started, if none is being made.
    void next();
    void watch();
    // A job ended: the Send ready, or failed; told (onChanged) if tell.
    void finishJob(std::unique_ptr<Job> job, bool tell = true);
    // Every JPEG 2000 Send queued, made now on this thread.
    void makeQuick();
    void stopJob(const std::string& id);
    bool writeThumb(const std::string& id, const ragtime::picture::Image& decoded) const;

    ragtime::picture::SendStore store_;
    std::vector<ragtime::picture::Send> sends_;
    std::unique_ptr<Job> job_;
    std::vector<std::unique_ptr<Job>> stopped_;     // told to stop, not yet joined
    std::string makingId_;
    bool paused_ = false;
    wxTimer timer_;
    static constexpr int WATCH_MS = 250;
};

// The picture's own text painted in a band along its bottom: white on a
// dark veil, sized to the picture. Unchanged when text is empty.
wxImage withSendText(const wxImage& picture, const wxString& text);

// The picture with no text on it, in a Send's folder beside the others.
constexpr const char* SEND_BASE = "base.png";

// How a Send goes in a gear with so many seconds allowed (0: as long as it
// takes): whole, or cut short to fit (image::cutToFit), or not at all.
struct SendFit
{
    uint64_t whole = 0;         // the stream's bytes
    uint64_t goes = 0;          // what goes: whole, a cut, or 0 if too slow
    double airSeconds = 0.0;    // for what goes
    bool cut() const { return goes > 0 && goes < whole; }
    bool tooSlow() const { return goes == 0; }
};
SendFit fitSend(const std::vector<uint8_t>& stream, const std::string& name, const std::string& callsign,
                const ragtime::link::ModeInfo& mode, int seconds, bool broadcast);
// "whole in 52 s", "cut to fit 30 s", "too slow".
wxString fitWords(const SendFit& fit);

// A thumbnail's longest side, in pixels, as kept on disk.
constexpr int SEND_THUMB_SIDE = 192;

#endif
