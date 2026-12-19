#ifndef RAGTIME_SPOT_CONNECTION_H
#define RAGTIME_SPOT_CONNECTION_H

#include "ragtime/spot/Feed.h"
#include "ragtime/spot/Mqtt.h"
#include "ragtime/spot/Spotter.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <wx/event.h>
#include <wx/socket.h>

// The sockets for spotting (docs/PSKREPORTER.md): a UDP socket that sends
// spot::Spotter's datagrams to PSKReporter, bound once so every datagram
// leaves from the same port (the server keeps our templates by it), and a
// TCP connection to the MQTT feed carrying spot::MqttSession, for spots of
// us. Names are looked up on a thread of their own, so a slow DNS never
// holds the window. Both are off until Settings > Spotting turns them on,
// and nothing goes to the real PSKReporter while the host is the bench's.
class SpotConnection : public wxEvtHandler
{
public:
    struct Settings
    {
        bool report = false;
        bool feed = false;
        bool test = false;      // PSKReporter's test listener, every report marked a test
        std::string reportHost = ragtime::spot::REPORT_HOST;
        int reportPort = ragtime::spot::REPORT_PORT;
        std::string feedHost = ragtime::spot::FEED_HOST;
        int feedPort = ragtime::spot::FEED_PORT;

        bool operator==(const Settings& o) const
        {
            return report == o.report && feed == o.feed && test == o.test && reportHost == o.reportHost
                   && reportPort == o.reportPort && feedHost == o.feedHost && feedPort == o.feedPort;
        }
    };

    // note: a line for the flight recorder.
    explicit SpotConnection(std::function<void(const std::string&)> note);
    ~SpotConnection() override;

    // Who we are, and what is on; changes take effect at once.
    void apply(const Settings& settings, const ragtime::spot::Receiver& receiver, uint64_t nowMs);
    // The host is the bench's: nothing is reported.
    void setBench(bool bench) { bench_ = bench; }

    void dial(uint64_t hz, uint64_t nowMs);
    void heard(const ragtime::spot::Heard& heard);
    // Once a second: sends what is due, keeps the feed alive, reconnects.
    void tick(uint64_t nowMs);
    // Spots of us that came from the feed since the last call, each once.
    std::vector<ragtime::spot::FeedSpot> takeFeedSpots();
    // Closing: what is queued goes, if the last send wasn't a minute ago,
    // and the feed is told goodbye.
    void quit(uint64_t nowMs);

    // For Settings: "Sent 12 stations, the last at 16:04Z; the next in
    // about 3 minutes. The feed: connected; the last spot of you at 16:05Z."
    std::string status(uint64_t nowMs) const;

private:
    struct Lookup;

    void startLookup(std::shared_ptr<Lookup>& lookup, const std::string& host, uint64_t nowMs);
    std::optional<std::string> lookedUp(std::shared_ptr<Lookup>& lookup);
    void send(const std::vector<std::vector<uint8_t>>& datagrams, uint64_t nowMs);
    void openFeed(uint64_t nowMs);
    void closeFeed(const std::string& why, uint64_t nowMs);
    void onSocket(wxSocketEvent& event);
    void pumpFeed(uint64_t nowMs);
    void writeFeed();
    bool blocked() const;

    std::function<void(const std::string&)> note_;
    Settings settings_;
    ragtime::spot::Receiver receiver_;
    bool bench_ = false;
    std::unique_ptr<ragtime::spot::Spotter> spotter_;

    // PSKReporter.
    wxDatagramSocket* udp_ = nullptr;
    std::shared_ptr<Lookup> reportLookup_;
    std::string reportIp_;
    uint64_t reportLookedUpMs_ = 0;
    std::string reportProblem_;

    // The feed.
    std::unique_ptr<ragtime::spot::MqttSession> mqtt_;
    wxSocketClient* tcp_ = nullptr;
    bool tcpUp_ = false;
    std::shared_ptr<Lookup> feedLookup_;
    std::string feedOut_;
    uint64_t feedRetryMs_ = 0;
    int feedFailures_ = 0;
    std::string feedProblem_;
    std::string feedState_;
    ragtime::spot::SeenSpots seen_;
    std::vector<ragtime::spot::FeedSpot> feedSpots_;
    uint64_t lastOfUsMs_ = 0;
    uint64_t lastOursLandedMs_ = 0;
};

#endif
