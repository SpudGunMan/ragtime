#ifndef RAGTIME_BAND_LISTENER_H
#define RAGTIME_BAND_LISTENER_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "ragtime/audio/EarAudio.h"
#include "ragtime/client/View.h"
#include "ragtime/ear/BandHistory.h"

// data2g-host's process, by the command port it listens on, when it runs on
// this machine: the Ear and the band listener tell several hosts apart by it.
std::optional<int> hostPid(const std::string& host, int commandPort);

// The waterfall for phones seated here (docs/ANDROID.md, "The waterfall";
// Settings > Station > Enable Remote Waterfall): the last three minutes of
// the band (ear::BandHistory), kept while a phone is connected, whether or
// not the Ear is open. It listens as the Ear does (audio::EarAudio),
// alongside data2g-host, to the card the host records from or the source
// picked in the Ear's Listen to, and never to the default input (Jeff,
// 2026-12-27), so a phone never gets the room's microphone unasked.
class BandListener
{
public:
    BandListener();
    ~BandListener();

    // Called once a second. on: the box is ticked; phone: one is seated
    // here. The rows are kept while on, and added to while a phone is there.
    // source: the Ear's Listen to, empty to follow data2g-host.
    void tick(bool on, bool phone, const std::string& source, const std::string& host, int commandPort);
    void stop();
    // data2g-host's PTT: rows heard while it is on are marked.
    void setTransmitting(bool on) { transmitting_ = on; }

    // The snapshot's "waterfall".
    ragtime::client::Waterfall state() const;
    // The rows a phone asks for by key (ear::BandHistory::ask), empty when
    // off or when it asks for something else.
    std::vector<uint8_t> bytes(const std::string& key) const;

private:
    void listen(bool on);

    std::unique_ptr<ragtime::audio::EarAudio> audio_;
    bool on_ = false;
    bool listening_ = false;
    std::string source_;
    std::string host_;
    int commandPort_ = 0;
    int ticks_ = 0;
    std::atomic<bool> transmitting_{false};

    // Filled on the sound's thread.
    mutable std::mutex mutex_;
    ragtime::ear::BandHistory history_;
};

#endif
