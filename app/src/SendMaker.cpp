#include "SendMaker.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/font.h>
#include <wx/graphics.h>
#include <wx/log.h>
#include <wx/utils.h>

#include "Language.h"
#include "Pictures.h"
#include "ragtime/files/SessionFiles.h"
#include "ragtime/broadcast/Airtime.h"
#include "ragtime/gearbox/Gearbox.h"
#include "ragtime/image/Codec.h"
#include "ragtime/image/Cut.h"
#include "ragtime/image/CoolChicEncode.h"

namespace picture = ragtime::picture;
using picture::Send;

namespace
{

uint64_t nowMs()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

wxString utf8(const std::string& text)
{
    return wxString::FromUTF8(text);
}

bool readBytes(const std::string& path, std::vector<uint8_t>& out)
{
    std::ifstream in(ragtime::files::pathFromUtf8(path), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !in.bad();
}

bool writeBytes(const std::string& path, const std::vector<uint8_t>& bytes)
{
    std::ofstream out(ragtime::files::pathFromUtf8(path), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
    return (bool)out;
}

// A PNG read quietly: a missing thumbnail is no error worth a box.
wxImage readPng(const std::string& path)
{
    if (!wxFileName::FileExists(utf8(path))) return wxImage();
    wxLogNull quiet;
    wxImage image;
    if (!image.LoadFile(utf8(path), wxBITMAP_TYPE_PNG)) return wxImage();
    return image;
}

} // namespace

SendMaker::SendMaker(const std::string& root)
    : store_(root)
    , timer_(this)
{
    wxFileName::Mkdir(utf8(root), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    // A Send left being made by a Ragtime that closed goes back in the
    // queue, and is made again from the start.
    store_.requeueUnfinished();
    reload();
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { watch(); }, timer_.GetId());
    // Once the window is up, not while it opens.
    CallAfter([this]() { next(); });
}

SendMaker::~SendMaker()
{
    timer_.Stop();
    if (job_)
    {
        job_->cancel = true;
        stopped_.push_back(std::move(job_));
    }
    for (std::unique_ptr<Job>& j : stopped_)
    {
        j->cancel = true;
        if (j->thread.joinable()) j->thread.join();
    }
    // What was being made is made again at the next start.
}

const Send* SendMaker::find(const std::string& id) const
{
    for (const Send& s : sends_)
        if (s.id == id) return &s;
    return nullptr;
}

void SendMaker::reload()
{
    sends_ = store_.list();
}

void SendMaker::changed()
{
    reload();
    if (onChanged) onChanged();
}

bool SendMaker::add(Send& send, const wxImage& picture, const wxImage& base, std::string& error)
{
    if (send.createdMs == 0) send.createdMs = nowMs();
    send.state = Send::State::Queued;
    send.error.clear();
    if (!store_.create(send, error)) return false;
    wxLogNull quiet;
    if (!picture.IsOk() || !picture.SaveFile(utf8(store_.path(send.id, picture::SEND_PICTURE)), wxBITMAP_TYPE_PNG))
    {
        store_.remove(send.id);
        error = tr("the picture couldn't be kept");
        return false;
    }
    if (base.IsOk()) base.SaveFile(utf8(store_.path(send.id, SEND_BASE)), wxBITMAP_TYPE_PNG);
    changed();
    next();
    return true;
}

bool SendMaker::update(Send send, bool remake, const wxImage& picture, const wxImage& base, std::string& error)
{
    const Send* was = find(send.id);
    if (was == nullptr)
    {
        error = tr("that Send is gone");
        return false;
    }
    if (remake)
    {
        stopJob(send.id);
        if (picture.IsOk())
        {
            wxLogNull quiet;
            if (!picture.SaveFile(utf8(store_.path(send.id, picture::SEND_PICTURE)), wxBITMAP_TYPE_PNG))
            {
                error = tr("the picture couldn't be kept");
                return false;
            }
            if (base.IsOk()) base.SaveFile(utf8(store_.path(send.id, SEND_BASE)), wxBITMAP_TYPE_PNG);
        }
        // The old stream and its thumbnail go; the new one is made anew.
        if (!was->file.empty()) wxRemoveFile(utf8(store_.path(send.id, was->file)));
        wxRemoveFile(utf8(store_.path(send.id, picture::SEND_THUMB)));
        send.state = Send::State::Queued;
        send.error.clear();
        send.bytes = 0;
        send.width = send.height = 0;
        send.madeMs = 0;
        send.makeSeconds = 0.0;
    }
    if (!store_.save(send, error)) return false;
    changed();
    if (remake) next();
    return true;
}

bool SendMaker::copy(const std::string& id, int seconds, const std::string& mode, const std::string& gear,
                     uint64_t budget, std::string& newId, std::string& error)
{
    const Send* was = find(id);
    if (was == nullptr)
    {
        error = tr("that Send is gone");
        return false;
    }
    wxImage from = picture(id);
    if (!from.IsOk())
    {
        error = tr("its picture is missing");
        return false;
    }
    Send send = *was;
    send.id.clear();
    send.createdMs = nowMs();
    send.seconds = seconds;
    send.mode = mode;
    send.gear = gear;
    send.budget = budget;
    send.bytes = 0;
    send.width = send.height = 0;
    send.madeMs = 0;
    send.makeSeconds = 0.0;
    if (!add(send, from, base(id), error)) return false;
    newId = send.id;
    return true;
}

bool SendMaker::keep(const std::string& name, const std::vector<uint8_t>& stream, const std::string& source,
                     std::string& newId, std::string& error)
{
    picture::Image decoded;
    if (!decodePicture(stream.data(), stream.size(), decoded, error)) return false;
    Send send;
    send.name = name;
    send.codec = picture::isCodestream(stream.data(), stream.size()) ? Send::Codec::Jpeg2000 : Send::Codec::CoolChic;
    send.file = picture::sendFileName(name, send.codec);
    send.source = source;
    send.side = std::max(decoded.width, decoded.height);
    send.createdMs = nowMs();
    send.madeMs = send.createdMs;
    send.state = Send::State::Ready;
    send.bytes = stream.size();
    send.budget = stream.size();
    send.width = decoded.width;
    send.height = decoded.height;
    if (!store_.create(send, error)) return false;
    wxLogNull quiet;
    if (!writeBytes(store_.path(send.id, send.file), stream)
        || !toWxImage(decoded).SaveFile(utf8(store_.path(send.id, picture::SEND_PICTURE)), wxBITMAP_TYPE_PNG))
    {
        store_.remove(send.id);
        error = tr("it couldn't be kept");
        return false;
    }
    writeThumb(send.id, decoded);
    newId = send.id;
    changed();
    return true;
}

void SendMaker::remove(const std::string& id)
{
    stopJob(id);
    store_.remove(id);
    changed();
    next();
}

void SendMaker::retry(const std::string& id)
{
    Send send;
    if (!store_.load(id, send) || send.state != Send::State::Failed) return;
    send.state = Send::State::Queued;
    send.error.clear();
    std::string error;
    store_.save(send, error);
    changed();
    next();
}

bool SendMaker::stream(const std::string& id, std::vector<uint8_t>& out) const
{
    const Send* send = find(id);
    if (send == nullptr || !send->ready()) return false;
    return readBytes(store_.path(id, send->file), out) && !out.empty();
}

wxImage SendMaker::thumb(const std::string& id) const
{
    wxImage image = readPng(store_.path(id, picture::SEND_THUMB));
    if (image.IsOk()) return image;
    return readPng(store_.path(id, picture::SEND_PICTURE));
}

wxImage SendMaker::picture(const std::string& id) const
{
    return readPng(store_.path(id, picture::SEND_PICTURE));
}

wxImage SendMaker::base(const std::string& id) const
{
    return readPng(store_.path(id, SEND_BASE));
}

void SendMaker::setPaused(bool paused)
{
    if (paused_ == paused) return;
    paused_ = paused;
    // A pause lets the Send being made finish; the next waits.
    if (!paused_) next();
    if (onChanged) onChanged();
}

double SendMaker::progress() const
{
    return job_ ? (double)job_->done : 0.0;
}

double SendMaker::elapsedSeconds() const
{
    if (!job_) return 0.0;
    return (double)(nowMs() - job_->startMs) / 1000.0;
}

wxImage SendMaker::takePreview()
{
    if (!job_) return wxImage();
    picture::Image now;
    {
        std::lock_guard<std::mutex> hold(job_->lock);
        if (!job_->fresh) return wxImage();
        now = std::move(job_->preview);
        job_->fresh = false;
    }
    return now.empty() ? wxImage() : toWxImage(now);
}

void SendMaker::makeQuick()
{
    // JPEG 2000 is made in a moment: here and now, so it needn't wait
    // behind a Cool-chic fit's minutes.
    std::vector<Send> quick;
    for (const Send& s : sends_)
        if (s.state == Send::State::Queued && s.codec == Send::Codec::Jpeg2000) quick.push_back(s);
    if (quick.empty()) return;
    wxBusyCursor busy;
    for (Send& send : quick)
    {
        wxImage from = picture(send.id);
        std::string error;
        auto job = std::make_unique<Job>();
        job->id = send.id;
        job->startMs = nowMs();
        if (!from.IsOk() || send.budget == 0)
        {
            job->error = !from.IsOk() ? tr("its picture is missing") : tr("no airtime was set for it");
            finishJob(std::move(job), false);
            continue;
        }
        picture::Image image = fromWxImage(from);
        if (picture::isGrey(image)) image = picture::toGrey(image);
        ragtime::image::Coded coded;
        job->ok = ragtime::image::encode(image, send.budget, coded, job->error) && !coded.bytes.empty();
        if (job->ok)
        {
            job->stream = std::move(coded.bytes);
            std::string why;
            if (!decodePicture(job->stream.data(), job->stream.size(), job->decoded, why)) job->decoded = picture::Image();
        }
        finishJob(std::move(job), false);
    }
    changed();
}

void SendMaker::next()
{
    if (paused_) return;
    makeQuick();
    if (job_) return;
    const Send* pick = nullptr;
    for (const Send& s : sends_)
    {
        if (s.state == Send::State::Queued)
        {
            pick = &s;
            break;
        }
    }
    if (pick == nullptr)
    {
        makingId_.clear();
        return;
    }
    Send send = *pick;
    wxImage from = picture(send.id);
    std::string error;
    if (!from.IsOk() || send.budget == 0)
    {
        send.state = Send::State::Failed;
        send.error = !from.IsOk() ? tr("its picture is missing") : tr("no airtime was set for it");
        store_.save(send, error);
        changed();
        CallAfter([this]() { next(); });
        return;
    }
    picture::Image image = fromWxImage(from);
    if (picture::isGrey(image)) image = picture::toGrey(image);
    send.state = Send::State::Making;
    store_.save(send, error);

    auto job = std::make_unique<Job>();
    job->id = send.id;
    job->startMs = nowMs();
    Job* j = job.get();
    const bool coolchic = send.codec == Send::Codec::CoolChic;
    const uint64_t budget = send.budget;
    // On a thread of its own, with its own copy of the picture; the
    // window only reads what it hands over, under its lock.
    job->thread = std::thread([j, image = std::move(image), coolchic, budget]() {
        std::vector<uint8_t> stream;
        std::string error;
        bool ok = false;
        if (coolchic)
        {
            ragtime::image::CoolChicOptions options;
            options.maxBytes = budget;
            ragtime::image::CoolChicResult result;
            ok = ragtime::image::coolchicEncode(
                image, options,
                [j](double done) {
                    j->done = done;
                    return !j->cancel;
                },
                result, error,
                [j](const picture::Image& now) {
                    std::lock_guard<std::mutex> hold(j->lock);
                    j->preview = now;
                    j->fresh = true;
                });
            if (ok) stream = std::move(result.stream);
        }
        else
        {
            ragtime::image::Coded coded;
            ok = ragtime::image::encode(image, budget, coded, error);
            if (ok) stream = std::move(coded.bytes);
        }
        picture::Image decoded;
        if (ok && !j->cancel)
        {
            std::string why;
            if (!decodePicture(stream.data(), stream.size(), decoded, why)) decoded = picture::Image();
        }
        {
            std::lock_guard<std::mutex> hold(j->lock);
            j->ok = ok && !stream.empty();
            j->stream = std::move(stream);
            j->decoded = std::move(decoded);
            j->error = error;
        }
        j->done = 1.0;
        j->finished = true;
    });
    job_ = std::move(job);
    makingId_ = send.id;
    timer_.Start(WATCH_MS);
    changed();
}

void SendMaker::watch()
{
    for (size_t i = 0; i < stopped_.size();)
    {
        if (stopped_[i]->finished)
        {
            stopped_[i]->thread.join();
            stopped_.erase(stopped_.begin() + (std::ptrdiff_t)i);
        }
        else
            i++;
    }
    if (!job_)
    {
        if (stopped_.empty()) timer_.Stop();
        return;
    }
    if (!job_->finished)
    {
        if (onProgress) onProgress();
        return;
    }
    job_->thread.join();
    std::unique_ptr<Job> ended = std::move(job_);
    makingId_.clear();
    finishJob(std::move(ended));
    if (stopped_.empty()) timer_.Stop();
    next();
}

void SendMaker::finishJob(std::unique_ptr<Job> job, bool tell)
{
    Send send;
    // Deleted while it was made: nothing to keep.
    if (!store_.load(job->id, send))
    {
        if (tell) changed();
        return;
    }
    std::string error;
    if (!job->ok)
    {
        send.state = Send::State::Failed;
        send.error = job->error.empty() ? tr("it couldn't be made") : job->error;
    }
    else if (!writeBytes(store_.path(send.id, send.file), job->stream))
    {
        send.state = Send::State::Failed;
        send.error = tr("it couldn't be kept on disk");
    }
    else
    {
        send.state = Send::State::Ready;
        send.error.clear();
        send.bytes = job->stream.size();
        send.madeMs = nowMs();
        send.makeSeconds = (double)(send.madeMs - job->startMs) / 1000.0;
        send.width = job->decoded.width;
        send.height = job->decoded.height;
        if (!job->decoded.empty()) writeThumb(send.id, job->decoded);
    }
    store_.save(send, error);
    if (tell) changed();
}

void SendMaker::stopJob(const std::string& id)
{
    if (!job_ || job_->id != id) return;
    job_->cancel = true;
    stopped_.push_back(std::move(job_));
    makingId_.clear();
    // The thread finishes a step or two later and is joined then.
    timer_.Start(WATCH_MS);
}

bool SendMaker::writeThumb(const std::string& id, const picture::Image& decoded) const
{
    wxImage image = toWxImage(decoded);
    if (!image.IsOk()) return false;
    int w = image.GetWidth(), h = image.GetHeight();
    const int side = std::max(w, h);
    if (side > SEND_THUMB_SIDE)
    {
        w = std::max(1, w * SEND_THUMB_SIDE / side);
        h = std::max(1, h * SEND_THUMB_SIDE / side);
        image = image.Scale(w, h, wxIMAGE_QUALITY_HIGH);
    }
    wxLogNull quiet;
    return image.SaveFile(utf8(store_.path(id, picture::SEND_THUMB)), wxBITMAP_TYPE_PNG);
}

wxImage withSendText(const wxImage& picture, const wxString& text)
{
    wxString line = text;
    line.Trim(true).Trim(false);
    if (!picture.IsOk() || line.empty()) return picture;
    const int w = picture.GetWidth(), h = picture.GetHeight();
    // Any transparency laid over white first, as the picture is coded.
    wxBitmap bitmap(picture.HasAlpha() ? toWxImage(fromWxImage(picture)) : picture);
    {
        wxMemoryDC dc(bitmap);
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (gc)
        {
            gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
            // Sized to the picture, so it reads the same at any size it is
            // made: about a fourteenth of its height, never tiny.
            double points = std::max(7.0, std::min(w, h) / 14.0);
            wxFont font(wxFontInfo(1).Bold().Family(wxFONTFAMILY_SWISS));
            font.SetFractionalPointSize(points * 72.0 / 96.0);
            gc->SetFont(font, *wxWHITE);
            double tw = 0, th = 0, descent = 0, leading = 0;
            gc->GetTextExtent(line, &tw, &th, &descent, &leading);
            // Too long for the width: smaller until it fits.
            const double room = w * 0.92;
            if (tw > room && tw > 0)
            {
                points *= room / tw;
                font.SetFractionalPointSize(std::max(4.0, points * 72.0 / 96.0));
                gc->SetFont(font, *wxWHITE);
                gc->GetTextExtent(line, &tw, &th, &descent, &leading);
            }
            const double pad = std::max(2.0, th * 0.25);
            const double band = th + 2 * pad;
            gc->SetPen(*wxTRANSPARENT_PEN);
            gc->SetBrush(wxBrush(wxColour(0, 0, 0, 150)));
            gc->DrawRectangle(0, h - band, w, band);
            gc->DrawText(line, (w - tw) / 2.0, h - band + pad);
        }
    }
    wxImage out = bitmap.ConvertToImage();
    if (out.HasAlpha()) out.ClearAlpha();
    return out;
}

namespace
{

double airFor(uint64_t bytes, const std::string& name, const std::string& callsign,
              const ragtime::link::ModeInfo& mode, bool broadcast)
{
    if (!mode.valid() || bytes == 0) return 0.0;
    if (broadcast) return ragtime::broadcast::estimateFile(bytes, name, callsign, mode).airSeconds;
    const double rate = picture::sessionBytesPerSecond(mode, 0.0);
    return rate > 0 ? ((double)bytes * (256.0 + 18.0) / 256.0 + 40.0) / rate : 0.0;
}

} // namespace

SendFit fitSend(const std::vector<uint8_t>& stream, const std::string& name, const std::string& callsign,
                const ragtime::link::ModeInfo& mode, int seconds, bool broadcast)
{
    SendFit fit;
    fit.whole = stream.size();
    if (stream.empty()) return fit;
    uint64_t budget = stream.size();
    if (seconds > 0 && mode.valid())
        budget = broadcast ? picture::broadcastBytesFor(seconds, name, callsign, mode)
                           : picture::sessionBytesFor(seconds, picture::sessionBytesPerSecond(mode, 0.0));
    fit.goes = ragtime::image::cutToFit(stream.data(), stream.size(), (size_t)budget);
    fit.airSeconds = airFor(fit.goes, name, callsign, mode, broadcast);
    return fit;
}

wxString fitWords(const SendFit& fit)
{
    const wxString time = wxString::FromUTF8(ragtime::gearbox::formatDuration(fit.airSeconds));
    if (fit.tooSlow()) return _("too slow");
    if (fit.cut()) return wxString::Format(_("cut to fit %s"), time);
    return wxString::Format(_("whole in %s"), time);
}
