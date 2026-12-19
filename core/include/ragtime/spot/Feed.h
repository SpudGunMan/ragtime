// Reading PSKReporter's spots back, from the MQTT feed at
// mqtt.pskreporter.info (Tom Fanning M0LTE's): who hears us.
//
// Ragtime subscribes to two narrow topics, as the feed asks (subscribe
// only to what you need, ideally your own callsign):
//
//   pskr/filter/v2raw/+/+/<us>/#        every spot of us, on any mode
//   pskr/filter/v2raw/+/DATA2G/+/<us>/#  our own Data2G reports, landed
//
// v2raw, not v2: v2 leaves out a spot with any part it can't place, and
// DATA2G is new to it. A callsign's '/' is '.' in a topic.
#ifndef RAGTIME_SPOT_FEED_H
#define RAGTIME_SPOT_FEED_H

#include "ragtime/radio/PathLog.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ragtime
{
namespace spot
{

constexpr const char* FEED_HOST = "mqtt.pskreporter.info";
constexpr uint16_t FEED_PORT = 1883;
constexpr const char* REPORT_HOST = "report.pskreporter.info";
constexpr uint16_t REPORT_PORT = 4739;
constexpr const char* TEST_HOST = "pskreporter.info";
constexpr uint16_t TEST_PORT = 14739;

// A callsign as a topic level: '/' becomes '.', upper case.
std::string topicCall(const std::string& call);
// The topic of spots where `call` was heard, on any mode.
std::string heardUsTopic(const std::string& call);
// The topic of `call`'s own Data2G reports.
std::string ourReportsTopic(const std::string& call);

// A client id of the feed's suggested shape, unique to this run:
// "ragtime-AG7EW-3f9a2c1b". Never '+' or '#'.
std::string feedClientId(const std::string& call, uint32_t random);

// One spot from the feed (its JSON: sq f md rp t t_tx sc sl rc rl b).
struct FeedSpot
{
    uint64_t sequence = 0;          // sq, unique per spot
    uint64_t frequencyHz = 0;       // f
    std::string mode;               // md
    std::optional<int> snrDb;       // rp
    uint64_t atSeconds = 0;         // t_tx when given, else t
    std::string sender;             // sc
    std::string senderLocator;      // sl
    std::string receiver;           // rc
    std::string receiverLocator;    // rl
    std::string band;               // b: "20m"
};

bool parseFeedSpot(const std::string& json, FeedSpot& out);

// Drops a spot seen already (the two topics can both carry one).
class SeenSpots
{
public:
    static constexpr size_t KEEP = 4096;
    // True the first time a sequence number comes.
    bool fresh(uint64_t sequence);

private:
    std::deque<uint64_t> order_;
    std::set<uint64_t> seen_;
};

// Is it a Data2G spot? The mode as the reporter sent it, any case.
bool isData2G(const FeedSpot& spot);

// The path log's line for a station that heard us: the station is the
// receiver, its S/N our signal there, the band ours (from its frequency),
// the dial 1500 Hz below the burst's centre as on USB. Only for a Data2G
// spot of us by someone else.
std::optional<radio::PathEntry> heardByEntry(const FeedSpot& spot, const std::string& ourCall);

} // namespace spot
} // namespace ragtime

#endif
