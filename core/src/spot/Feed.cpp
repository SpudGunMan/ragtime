#include "ragtime/spot/Feed.h"

#include "ragtime/globus/Globe.h"
#include "ragtime/json/Json.h"
#include "ragtime/protocol/Fields.h"
#include "ragtime/radio/Bands.h"
#include "ragtime/spot/Spotter.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

namespace ragtime
{
namespace spot
{

std::string topicCall(const std::string& call)
{
    std::string out;
    for (char c : call)
    {
        if (c == '/') out += '.';
        else if (c == '+' || c == '#') continue;
        else out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string heardUsTopic(const std::string& call)
{
    return "pskr/filter/v2raw/+/+/" + topicCall(call) + "/#";
}

std::string ourReportsTopic(const std::string& call)
{
    return std::string("pskr/filter/v2raw/+/") + MODE_NAME + "/+/" + topicCall(call) + "/#";
}

std::string feedClientId(const std::string& call, uint32_t random)
{
    char hex[9];
    std::snprintf(hex, sizeof hex, "%08x", random);
    return "ragtime-" + topicCall(call) + "-" + hex;
}

bool parseFeedSpot(const std::string& text, FeedSpot& out)
{
    json::Value v;
    if (!json::parse(text, v, nullptr) || !v.isObject()) return false;
    const std::string* sc = v.stringAt("sc");
    const std::string* rc = v.stringAt("rc");
    std::optional<double> sq = v.numberAt("sq");
    if (sc == nullptr || rc == nullptr || !sq || *sq < 0) return false;
    FeedSpot s;
    s.sequence = static_cast<uint64_t>(*sq);
    s.sender = *sc;
    s.receiver = *rc;
    if (std::optional<double> f = v.numberAt("f"); f && *f > 0) s.frequencyHz = static_cast<uint64_t>(std::llround(*f));
    if (const std::string* md = v.stringAt("md")) s.mode = *md;
    if (std::optional<double> rp = v.numberAt("rp")) s.snrDb = static_cast<int>(std::lround(*rp));
    std::optional<double> t = v.numberAt("t_tx");
    if (!t) t = v.numberAt("t");
    if (t && *t > 0) s.atSeconds = static_cast<uint64_t>(*t);
    if (const std::string* sl = v.stringAt("sl")) s.senderLocator = *sl;
    if (const std::string* rl = v.stringAt("rl")) s.receiverLocator = *rl;
    if (const std::string* b = v.stringAt("b")) s.band = *b;
    out = std::move(s);
    return true;
}

bool SeenSpots::fresh(uint64_t sequence)
{
    if (!seen_.insert(sequence).second) return false;
    order_.push_back(sequence);
    if (order_.size() > KEEP)
    {
        seen_.erase(order_.front());
        order_.pop_front();
    }
    return true;
}

bool isData2G(const FeedSpot& spot)
{
    std::string mode;
    for (char c : spot.mode) mode += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return mode == MODE_NAME;
}

std::optional<radio::PathEntry> heardByEntry(const FeedSpot& spot, const std::string& ourCall)
{
    if (!isData2G(spot)) return std::nullopt;
    std::string us = protocol::normalCallsign(ourCall);
    std::string sender = protocol::normalCallsign(spot.sender);
    std::string receiver = protocol::normalCallsign(spot.receiver);
    if (us.empty() || sender != us || receiver.empty() || receiver == us) return std::nullopt;
    if (spot.atSeconds == 0) return std::nullopt;

    radio::PathEntry e;
    e.atMs = spot.atSeconds * 1000;
    e.call = receiver;
    if (spot.snrDb) e.snrDb = *spot.snrDb;
    e.mode = MODE_NAME;
    if (spot.frequencyHz > AUDIO_CENTRE_HZ)
    {
        e.dialHz = spot.frequencyHz - AUDIO_CENTRE_HZ;
        e.band = radio::bandOf(spot.frequencyHz);
    }
    e.locator = globus::tidyLocator(spot.receiverLocator);
    if (e.locator.empty() && spot.receiverLocator.size() > 6)
        e.locator = globus::tidyLocator(spot.receiverLocator.substr(0, 6));
    e.heardBy = true;
    return e;
}

} // namespace spot
} // namespace ragtime
