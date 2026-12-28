#include "BandListener.h"

#include <chrono>
#include <cstddef>
#include <random>

#include "ragtime/Translate.h"

using namespace ragtime;

namespace
{

constexpr int HOST_LOOK_TICKS = 5;      // every 5 s, as the Ear

uint64_t nowMs()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool onThisMachine(const std::string& host)
{
    return host.empty() || host == "127.0.0.1" || host == "localhost" || host == "::1" || host.rfind("127.", 0) == 0;
}

} // namespace

std::optional<int> hostPid(const std::string& host, int commandPort)
{
    if (commandPort <= 0 || !onThisMachine(host)) return std::nullopt;
    return audio::processListeningOn(commandPort);
}

BandListener::BandListener()
    : audio_(audio::makeEarAudio(false))
    , history_((uint32_t)std::random_device()())
{
}

BandListener::~BandListener()
{
    stop();
}

void BandListener::tick(bool on, bool phone, const std::string& source, const std::string& host, int commandPort)
{
    if (on_ && !on)
    {
        listen(false);
        std::lock_guard<std::mutex> lock(mutex_);
        history_.clear();
    }
    on_ = on;
    const bool hostMoved = host != host_ || commandPort != commandPort_;
    host_ = host;
    commandPort_ = commandPort;
    if (source != source_)
    {
        source_ = source;
        audio_->choose(source_);
        // Another source is another band: none of the last one's rows.
        std::lock_guard<std::mutex> lock(mutex_);
        history_.clear();
    }
    listen(on && phone);
    if (!listening_) return;
    if (hostMoved || (++ticks_ % HOST_LOOK_TICKS == 0 && audio_->status().host.candidates > 1))
        audio_->setHostPid(hostPid(host_, commandPort_));
}

void BandListener::stop()
{
    listen(false);
}

void BandListener::listen(bool on)
{
    if (on == listening_) return;
    listening_ = on;
    if (!on)
    {
        audio_->stop();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        history_.pause();
    }
    audio_->setHostPid(hostPid(host_, commandPort_));
    audio_->choose(source_);
    audio_->start(
        [this](const float* samples, std::size_t n, int rate) {
            std::lock_guard<std::mutex> lock(mutex_);
            history_.push(samples, n, rate, transmitting_, nowMs());
        },
        nullptr);
}

client::Waterfall BandListener::state() const
{
    client::Waterfall w;
    w.on = on_;
    if (!on_ || !listening_) return w;
    const audio::EarStatus s = audio_->status();
    w.listening = s.streaming;
    w.source = s.listeningDescription;
    if (s.streaming) return w;
    if (!s.available || !s.problem.empty())
        w.why = s.problem;
    else if (s.listening != 0)
        w.why = tr("Waiting for audio.");
    else if (!s.following)
        w.why = tr("The source picked in the Ear isn't there.");
    else
        w.why = s.host.why.empty() ? std::string() : s.host.why + ".";
    return w;
}

std::vector<uint8_t> BandListener::bytes(const std::string& key) const
{
    const std::optional<ear::BandHistory::Ask> ask = ear::BandHistory::ask(key);
    if (!on_ || !ask) return {};
    std::lock_guard<std::mutex> lock(mutex_);
    return history_.since(*ask);
}
