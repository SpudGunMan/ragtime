// Check in by Hand (docs/PROTOCOL.md, "Roll calls"): what a Hand's 63 bits
// say, the RollCall record, and a roll call end to end, with stations
// each a BroadcastChat on its own HostLink, joined by a little host in
// memory that carries frames with their Hand references, keeps each HAND
// SEND and HAND LISTEN, and lands the Hands in the window (two in one
// channel collide). No sockets.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/broadcast/Airtime.h"
#include "ragtime/broadcast/BroadcastChat.h"
#include "ragtime/broadcast/BroadcastFiles.h"
#include "ragtime/broadcast/Seals.h"
#include "ragtime/broadcast/Stations.h"
#include "ragtime/link/Data2GLink.h"
#include "ragtime/link/HostLink.h"
#include "ragtime/protocol/Hands.h"
#include "ragtime/protocol/Records.h"

using namespace ragtime;
using broadcast::BroadcastChat;
using broadcast::Message;
using broadcast::Seals;
using link::HostLink;

namespace
{

uint64_t now = 1792627200000; // 2026-10-22 00:00 UTC

constexpr int GROUP_PORT = 2;

//-------------------------------------------------------------------------
// The payload
//-------------------------------------------------------------------------

void testStandardCalls()
{
    for (const char* call : {"W1AW", "AG7EW", "KC2G", "2E0ABC", "VK2ABC", "JA1RT", "G4XYZ", "K1A", "4X1AB"})
    {
        std::optional<uint32_t> packed = protocol::packStandardCall(call);
        CHECK(packed.has_value());
        if (!packed) continue;
        CHECK(*packed < protocol::STANDARD_CALLS);
        CHECK_EQ(protocol::unpackStandardCall(*packed), std::string(call));
    }
    // '/', '-', too long, no digit in place, digits after the digit.
    for (const char* call : {"N0CALL", "AG7EW/P", "AG7EW-1", "VE3/AG7EW", "3DA0XYZ", "ABCDE", "W1", "W12A3", "TEST1"})
        CHECK(!protocol::packStandardCall(call).has_value());
    // Different calls, different numbers.
    CHECK(*protocol::packStandardCall("W1AW") != *protocol::packStandardCall("W1AX"));
    // Numbers no call has: past the end, or not the one way of writing it.
    CHECK(protocol::unpackStandardCall(protocol::STANDARD_CALLS).empty());
    CHECK(protocol::unpackStandardCall(0).empty());     // "  0   ": no letters
}

void testSquares()
{
    CHECK_EQ(protocol::unpackSquare(protocol::packSquare("CN87")), std::string("CN87"));
    CHECK_EQ(protocol::unpackSquare(protocol::packSquare("fn31pr")), std::string("FN31"));
    CHECK_EQ(protocol::unpackSquare(protocol::packSquare("RR99")), std::string("RR99"));
    CHECK_EQ(protocol::packSquare(""), protocol::LOCATOR_NONE);
    CHECK_EQ(protocol::packSquare("ZZ99"), protocol::LOCATOR_NONE);
    CHECK(protocol::unpackSquare(protocol::LOCATOR_NONE).empty());
}

void testHandPayload()
{
    protocol::HandCheckIn hand;
    hand.call = "AG7EW";
    hand.locator = "CN87ts";
    hand.snr = -12.4;
    hand.acceptsSessions = true;
    hand.narrow = true;
    uint64_t bits = protocol::packHand(hand);
    CHECK(bits != 0);
    CHECK((bits >> 63) == 0);
    std::optional<protocol::HandCheckIn> back = protocol::unpackHand(bits);
    CHECK(back.has_value());
    if (back)
    {
        CHECK_EQ(back->call, std::string("AG7EW"));
        CHECK(!back->hash);
        CHECK_EQ(back->locator, std::string("CN87"));
        CHECK(back->snr && *back->snr == -12.0);
        CHECK(back->acceptsSessions && back->narrow && !back->automatic);
    }

    // A call that isn't standard goes as its hash; no locator, no S/N.
    protocol::HandCheckIn odd;
    odd.call = "ag7ew/p";
    odd.snr = 99.0;     // clamped to +32
    std::optional<protocol::HandCheckIn> got = protocol::unpackHand(protocol::packHand(odd));
    CHECK(got.has_value());
    if (got)
    {
        CHECK(got->call.empty());
        CHECK(got->hash && *got->hash == protocol::handCallHash("AG7EW/P"));
        CHECK(got->locator.empty());
        CHECK(got->snr && *got->snr == 32.0);
        CHECK(!got->acceptsSessions);
    }
    protocol::HandCheckIn quiet;
    quiet.call = "W1AW";
    got = protocol::unpackHand(protocol::packHand(quiet));
    CHECK(got && !got->snr && got->locator.empty());

    // Not a callsign: nothing to send.
    protocol::HandCheckIn bad;
    bad.call = "not a call";
    CHECK_EQ(protocol::packHand(bad), (uint64_t)0);

    // Signs of a false decode: spare bits, another version, a call number
    // never sent, a square past RR99.
    CHECK(!protocol::unpackHand(bits | 1));
    CHECK(!protocol::unpackHand(bits | (uint64_t(1) << 60)));
    uint64_t gap = (bits & ~(uint64_t(0x0FFFFFFF) << 32)) | ((uint64_t)(protocol::STANDARD_CALLS + 5) << 32);
    CHECK(!protocol::unpackHand(gap));
    uint64_t pastRR = (bits & ~(uint64_t(0x7FFF) << 17)) | (uint64_t(32500) << 17);
    CHECK(!protocol::unpackHand(pastRR));
}

void testChannels()
{
    // Within the width, and spread: 40 calls don't all share a channel.
    std::set<int> used;
    for (int i = 0; i < 40; i++)
    {
        std::string call = "W" + std::to_string(i % 10) + std::string(1, (char)('A' + i / 10)) + "AA";
        int c = protocol::rollCallChannel(call, 1234, 40);
        CHECK(c >= 0 && c < 40);
        used.insert(c);
        CHECK(protocol::rollCallChannelFits(call, 1234, c, 40));
        // A 500 Hz station answers within its 8, and still fits.
        int narrow = protocol::rollCallChannel(call, 1234, 8);
        CHECK(narrow >= 0 && narrow < 8);
        CHECK(protocol::rollCallChannelFits(call, 1234, narrow, 40));
    }
    CHECK(used.size() > 15);
    // A window's channels in a byte: the first so many, then WIDE's.
    auto window = [](int channels) { return protocol::handWindowOf((uint8_t)channels); };
    CHECK(!window(0) && !window(61) && !window(255));
    CHECK(window(8) && window(8)->count == 8 && !window(8)->wide);
    CHECK(window(40) && window(40)->count == 40 && !window(40)->wide);
    CHECK(window(41) && window(41)->count == 1 && window(41)->wide);
    CHECK(window(60) && window(60)->count == 20 && window(60)->wide);
    // Each round shuffles: some call moves.
    bool moved = false;
    for (const char* call : {"W1AW", "KC2G", "AG7EW", "G4XYZ"})
        moved = moved || protocol::rollCallChannel(call, 1, 40) != protocol::rollCallChannel(call, 2, 40);
    CHECK(moved);
    // The tag is net control's and the round's.
    CHECK(protocol::rollCallTag("W1AW", 7) >= 0 && protocol::rollCallTag("W1AW", 7) <= 255);
    CHECK(protocol::rollCallTag("W1AW", 7) == protocol::rollCallTag("w1aw", 7));
}

//-------------------------------------------------------------------------
// A roll call on the air
//-------------------------------------------------------------------------

struct End
{
    End(const std::string& call, const std::string& locator, double heardAtDb, bool narrow = false)
        : link({call, true, narrow}), chat(link), seals(link, chat), db(heardAtDb)
    {
        BroadcastChat::Settings s;
        s.callsign = call;
        s.locator = locator;
        s.software = "Ragtime test";
        chat.setSettings(s, 0);
        stations.setMyCallsign(call);
        // Chat goes unsealed here but in testRepairsByHand.
        seals.setChain(call, broadcast::Seals::Chain());
        seals.setMode("qpsk-r1/3");
        chat.onItems([this](const std::vector<protocol::Record>& items, uint64_t burst, const std::string& mode,
                            uint64_t at) { seals.going(items, burst, mode, at); });
    }

    // Broadcast files too, for the tests that send one.
    void withFiles() { files = std::make_unique<broadcast::BroadcastFiles>(link, chat, seals); }

    void events()
    {
        for (const HostLink::Event& e : link.takeEvents())
        {
            seals.onEvent(e, now);
            if (files) files->onEvent(e, now);
            for (const protocol::Record& r : chat.onEvent(e, now))
            {
                stations.onRecord(r, now);
                seals.onRecord(r, now);
                if (files) files->onRecord(r, now);
                heard.push_back({now, r});
            }
            for (std::vector<protocol::Record> again = seals.takeRebuilt(); !again.empty(); again = seals.takeRebuilt())
            {
                for (const protocol::Record& r : again)
                {
                    chat.onRebuilt(r, now);
                    seals.onRecord(r, now);
                }
            }
        }
        for (const Message::Hand& h : chat.takeHandCheckIns())
        {
            stations.handCheckIn(h.call, h.locator, h.acceptsSessions, h.automatic, now);
            stations.heard(h.call, now, h.snr);
        }
        for (const std::string& n : chat.takeHandNotes()) notes.push_back(n);
    }

    void say(const std::string& text) { link.commandBytes(text.data(), text.size(), now); }

    HostLink link;
    BroadcastChat chat;
    broadcast::Seals seals;
    broadcast::Stations stations;
    std::unique_ptr<broadcast::BroadcastFiles> files;
    link::KissDecoder kiss;
    std::vector<std::pair<uint64_t, protocol::Record>> heard;   // every record heard, and when
    // A frame with a record this says is lost isn't heard here.
    std::function<bool(const protocol::Record&)> lose;
    // A later version of this station: each record as it goes on the air.
    std::function<void(protocol::Record&)> alter;
    double db;                      // how loud the others hear this station
    bool deaf = false;              // hears nothing on the air
    bool holdBursts = false;        // the host keeps our bursts (the channel busy)
    std::vector<uint8_t> heldKiss;
    std::vector<std::string> notes;

    struct Window
    {
        int tag = 0;
        uint16_t ack = 0;
        std::vector<int> channels;
        bool open = false;
        uint64_t openMs = 0;    // its burst went then
        bool wide = false;
        // A Hand call's (Data2G PR #506): it goes at the next step.
        bool call = false;
        double delayS = 0.0;
        int client = 0;
    };
    std::optional<Window> window;
    struct Hand
    {
        int ref = 0, tag = 0, channel = 0;
        uint64_t payload = 0;
        bool wide = false;
    };
    std::optional<Hand> hand;
    std::vector<std::string> lines;     // every command line it sent
    // The answer to HAND CANCEL, asked as the link comes up (issue #263).
    // WRONG here leaves these hosts showing Hands by their REFs, as before
    // Ragtime asked; a test that wants a host saying so at once sets OK.
    std::string probeAnswer = "WRONG";
    // A host with Hand calls and WIDE Hands (Data2G 1.0.0-beta4), as its
    // VERSION says (false: beta3's); refuseCalls: it answers HAND CALL
    // WRONG all the same.
    bool calls = true;
    bool refuseCalls = false;
    // Simulates data2g-host --kiss-bw 500 (MODES lists only 500 Hz modes while
    // narrow is off) and another command client setting BW500 on data2g-host
    // (HAND SEND refuses channels outside 500 Hz with WRONG).
    bool kissBw500 = false;
    bool externalBw500 = false;
    bool refuseHands = false;
};

int refs = 0;

// Every burst keyed, and by whom, so a burst over a Hand's slot can spoil
// it: a Hand is some 19 dB under the noise, and a data burst far over it.
struct Keyed
{
    const End* by = nullptr;
    uint64_t atMs = 0;
    size_t frames = 0;
    std::vector<protocol::RecordType> types;
    bool round = false;     // a seal in it has its round (a Hand window after it)
    bool has(protocol::RecordType type) const
    {
        return std::find(types.begin(), types.end(), type) != types.end();
    }
};
std::vector<Keyed> keyed;
constexpr uint64_t BURST_MS = 1500;     // one codeword, as MODES has it

std::vector<std::string> words(const std::string& line)
{
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string w; in >> w;) out.push_back(w);
    return out;
}

// The host in memory, for every end at once.
void step(std::vector<End*> ends)
{
    for (End* end : ends)
    {
        std::string lines = end->link.takeCommandOutput();
        std::string replies;
        size_t at = 0;
        while (at < lines.size())
        {
            size_t cr = lines.find('\r', at);
            std::string line = lines.substr(at, cr - at);
            at = cr + 1;
            end->lines.push_back(line);
            std::vector<std::string> w = words(line);
            if (line.compare(0, 10, "BCAST OPEN") == 0)
                replies += "BCAST PORT " + std::to_string(GROUP_PORT) + "\r";
            else if (line == "MODES")
                replies += end->kissBw500
                               ? "MODE fsk16r25-r1/3 500 38 9 4.98 89.22\rOK\r"
                               : "MODE qpsk-r1/3 2300 32 64 1.50 20.00\rMODE fsk16r25-r1/3 500 38 9 4.98 89.22\rOK\r";
            else if ((w.size() == 7 || (w.size() == 8 && w[7] == "WIDE")) && w[0] == "HAND" && w[1] == "SEND")
            {
                bool wide = w.size() == 8;
                int ch = std::stoi(w[5]);
                int limit = wide ? link::wideHandChannelsWithin(500) : link::handChannelsWithin(500);
                if (end->refuseHands || (end->externalBw500 && ch >= limit))
                {
                    replies += "WRONG\r";
                    continue;
                }
                end->hand = End::Hand{std::stoi(w[2]), std::stoi(w[3]), ch,
                                      std::stoull(w[6], nullptr, 16), wide};
                replies += "OK\r";
            }
            else if (line == "VERSION")
                replies += end->calls ? "VERSION Data2G 1.0.0-beta4\r" : "VERSION Data2G 1.0.0-beta3\r";
            else if (w.size() >= 7 && w[0] == "HAND" && w[1] == "CALL")
            {
                if (!end->calls || end->refuseCalls || end->window)
                {
                    replies += "WRONG\r";
                    continue;
                }
                End::Window win;
                win.tag = std::stoi(w[3]);
                for (int c = 0; c < std::stoi(w[4]); c++) win.channels.push_back(c);
                win.client = std::stoi(w[5]);
                win.delayS = std::stod(w[2]);
                win.wide = w.size() == 8 && w[7] == "WIDE";
                win.call = true;
                end->window = win;
                replies += "OK\r";
            }
            else if (line == "HAND CANCEL")
                replies += end->probeAnswer + "\r";
            else if (w.size() >= 6 && w[0] == "HAND" && w[1] == "LISTEN")
            {
                End::Window win;
                win.tag = std::stoi(w[3]);
                win.ack = (uint16_t)std::stoul(w[4], nullptr, 16);
                for (size_t i = 5; i < w.size(); i++)
                {
                    if (w[i] == "WIDE") win.wide = true;
                    else win.channels.push_back(std::stoi(w[i]));
                }
                end->window = win;
                replies += "OK\r";
            }
            else
                replies += "OK\r";
        }
        if (!replies.empty()) end->say(replies);

        // A Hand call armed goes now, ahead of the KISS queue: HAND CALLED,
        // and the others hear its REF and CALL lines.
        if (end->window && end->window->call && !end->window->open && !end->holdBursts)
        {
            end->window->open = true;
            end->window->openMs = now;
            keyed.push_back({end, now, 0, {}});
            end->say("HAND CALLED\r");
            int ref = ++refs;
            for (End* other : ends)
            {
                if (other == end || other->deaf || !other->calls) continue;
                char line[160];
                std::snprintf(line, sizeof line, "REF %d 100.00 0.0 %.1f\rCALL %d %s %d %.1f %d %d%s\r", ref,
                              end->db, ref, end->link.settings().callsign.c_str(), end->window->tag,
                              end->window->delayS, (int)end->window->channels.size(), end->window->client,
                              end->window->wide ? " WIDE" : "");
                other->say(line);
            }
        }

        std::vector<uint8_t> out = end->link.takeKissOutput();
        end->heldKiss.insert(end->heldKiss.end(), out.begin(), out.end());
        if (end->holdBursts) continue;
        out.swap(end->heldKiss);
        end->heldKiss.clear();
        std::vector<link::KissFrame> frames;
        end->kiss.feed(out.data(), out.size(), frames);
        bool sent = false;
        for (const link::KissFrame& f : frames)
        {
            if (f.command != link::KISS_ACKMODE || f.payload.size() < 2) continue;
            sent = true;
            uint16_t tag = (uint16_t)((f.payload[0] << 8) | f.payload[1]);
            if (end->window && tag == end->window->ack && !end->window->open)
            {
                end->window->open = true;
                end->window->openMs = now;
            }
        }
        if (!sent) continue;
        keyed.push_back({end, now, 0, {}});
        for (const link::KissFrame& f : frames)
        {
            if (f.command != link::KISS_ACKMODE || f.payload.size() < 2) continue;
            std::vector<protocol::Record> records;
            protocol::decodeFrame(std::vector<uint8_t>(f.payload.begin() + 2, f.payload.end()), records);
            keyed.back().frames++;
            for (const protocol::Record& r : records)
            {
                keyed.back().types.push_back((protocol::RecordType)r.type());
                const protocol::Seal* seal = r.as<protocol::Seal>();
                if (seal != nullptr && seal->round) keyed.back().round = true;
            }
        }
        int ref = ++refs;
        for (End* other : ends)
        {
            if (other == end || other->deaf) continue;
            char refLine[96];
            std::snprintf(refLine, sizeof refLine, "REF %d 100.00 0.0 %.1f", ref, end->db);
            std::vector<uint8_t> payload{link::KISS_REF};
            payload.insert(payload.end(), refLine, refLine + std::char_traits<char>::length(refLine));
            std::vector<uint8_t> in = link::kissEncodeSetHardware(0, payload);
            for (const link::KissFrame& f : frames)
            {
                if (f.command != link::KISS_ACKMODE || f.payload.size() < 2) continue;
                std::vector<uint8_t> data(f.payload.begin() + 2, f.payload.end());
                if (end->alter)
                {
                    std::vector<protocol::Record> records;
                    protocol::decodeFrame(data, records);
                    for (protocol::Record& r : records) end->alter(r);
                    data = protocol::encodeFrame(records);
                }
                if (other->lose)
                {
                    std::vector<protocol::Record> records;
                    protocol::decodeFrame(data, records);
                    if (std::any_of(records.begin(), records.end(), other->lose)) continue;
                }
                std::vector<uint8_t> k = link::kissEncode(GROUP_PORT, data);
                in.insert(in.end(), k.begin(), k.end());
            }
            other->link.kissBytes(in.data(), in.size(), now);
        }
        for (const link::KissFrame& f : frames)
        {
            if (f.command != link::KISS_ACKMODE || f.payload.size() < 2) continue;
            uint16_t tag = (uint16_t)((f.payload[0] << 8) | f.payload[1]);
            std::vector<uint8_t> ack = link::kissEncodeAckMode(GROUP_PORT, tag, {});
            end->link.kissBytes(ack.data(), ack.size(), now);
        }
    }
    for (End* end : ends)
    {
        end->link.tick(now);
        end->events();
        end->chat.tick(now);
        end->seals.tick(now);
        if (end->files) end->files->tick(now);
    }
}

// The Hands waiting go into each open window: heard if the tag and
// channel match, two in one channel lost; then the window ends, the delay
// and the Hand after the burst (or now, for a test that stepped there).
void raiseHands(std::vector<End*> ends, bool jump = true)
{
    if (jump) now += (uint64_t)((3.0 + link::HAND_SECONDS + link::HAND_SEARCH_S + 0.4) * 1000.0);
    for (End* net : ends)
    {
        if (!net->window || !net->window->open) continue;
        // The Hands' slot: the delay after its burst, give or take the
        // search. Another station's burst on the air in it spoils them all.
        uint64_t from = net->window->openMs + (uint64_t)((3.0 - link::HAND_SEARCH_S) * 1000.0);
        uint64_t to = net->window->openMs + (uint64_t)((3.0 + link::HAND_SECONDS + link::HAND_SEARCH_S) * 1000.0);
        bool spoilt = std::any_of(keyed.begin(), keyed.end(), [&](const Keyed& k) {
            return k.by != net && k.atMs < to && k.atMs + BURST_MS > from;
        });
        std::map<int, std::vector<End*>> byChannel;
        for (End* end : ends)
        {
            if (end == net || !end->hand) continue;
            if (spoilt || end->hand->tag != net->window->tag || end->hand->wide != net->window->wide) continue;
            if (std::find(net->window->channels.begin(), net->window->channels.end(), end->hand->channel)
                == net->window->channels.end())
                continue;
            byChannel[end->hand->channel].push_back(end);
        }
        std::string replies;
        for (const auto& [channel, in] : byChannel)
        {
            if (in.size() != 1) continue;
            char line[96];
            std::snprintf(line, sizeof line, "HAND %d %016llx %.1f 20\r", channel,
                          (unsigned long long)in[0]->hand->payload, in[0]->db);
            replies += line;
        }
        replies += "HAND END\r";
        net->say(replies);
        net->window.reset();
    }
    for (End* end : ends)
    {
        if (!end->hand) continue;
        end->say("HAND SENT " + std::to_string(end->hand->channel) + "\r");
        end->hand.reset();
    }
    for (End* end : ends)
    {
        end->events();
    }
}

void settle(std::vector<End*> ends, int steps = 8)
{
    for (int i = 0; i < steps; i++)
    {
        now += 100;
        step(ends);
    }
}

void up(std::vector<End*> ends)
{
    for (End* end : ends) end->link.commandUp(now);
    settle(ends);
}

const Message* rollRow(const End& end)
{
    for (auto it = end.chat.messages().rbegin(); it != end.chat.messages().rend(); ++it)
    {
        if (it->kind == Message::Kind::RollCall && it->ours) return &*it;
    }
    return nullptr;
}

// The row of a station's roll call we heard, the newest.
const Message* theirRow(const End& end)
{
    for (auto it = end.chat.messages().rbegin(); it != end.chat.messages().rend(); ++it)
    {
        if (it->kind == Message::Kind::RollCall && !it->ours) return &*it;
    }
    return nullptr;
}

bool hasHand(const Message* row, const std::string& call)
{
    if (row == nullptr) return false;
    return std::any_of(row->hands.begin(), row->hands.end(), [&](const Message::Hand& h) { return h.call == call; });
}

void testCheckInCallsTheRoll()
{
    End a("W1AW", "FN31pr", 9.0);
    End b("KC2G", "FN20", -6.0);
    End c("G4XYZ", "IO91wm", 3.0, true);    // 500 Hz: 8 channels
    std::vector<End*> all{&a, &b, &c};
    up(all);

    // Before any burst heard, and with HAND CANCEL refused, the host hasn't
    // shown Hands: a plain check-in, with a row that says why (issue #263).
    CHECK(!a.chat.canCallRoll());
    CHECK(a.link.handsMissing());
    CHECK(a.chat.whyNoRollCall().find("older than Data2G PR #146") != std::string::npos);
    CHECK(a.chat.checkIn("", now));
    const Message* plain = rollRow(a);
    CHECK(plain != nullptr && plain->roll == Message::Roll::NoWindow && plain->rollChannels == 0);
    if (plain != nullptr) CHECK(rollCallLine(*plain).find("Your check-in, queued: no roll call, this data2g-host") == 0);
    CHECK(!a.chat.rollUnderWay());
    settle(all);
    plain = rollRow(a);
    CHECK(plain != nullptr && plain->state == Message::State::Sent);
    if (plain != nullptr) CHECK(rollCallLine(*plain).find("You checked in, with no roll call: this data2g-host") == 0);
    CHECK(!a.lines.empty()
          && std::none_of(a.lines.begin(), a.lines.end(), [](const std::string& l) { return l.rfind("HAND LISTEN", 0) == 0; }));
    // B's message is heard with a reference, so A's host has shown Hands.
    CHECK(!b.chat.send("Evening all", "", now).empty());
    settle(all);
    CHECK(a.link.handsSeen());
    CHECK(a.chat.canCallRoll());

    // A checks in again: a Hand call, a burst with no frames, opening a
    // window of 20 WIDE channels (a net of two).
    b.lines.clear();
    c.lines.clear();
    size_t keyedBefore = keyed.size();
    CHECK(a.chat.checkIn("", now));
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->ours && row->rollChannels == 20 && row->rollWide);
    CHECK(!a.chat.canCallRoll());   // one at a time
    settle(all);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Listening);
    CHECK(keyed.size() == keyedBefore + 1 && keyed.back().by == &a);
    if (keyed.size() == keyedBefore + 1) CHECK_EQ(keyed.back().frames, (size_t)0);
    CHECK(std::any_of(a.lines.begin(), a.lines.end(), [](const std::string& l) { return l.rfind("HAND CALL 3.", 0) == 0; }));
    CHECK(std::none_of(a.lines.begin(), a.lines.end(), [](const std::string& l) { return l.rfind("HAND LISTEN", 0) == 0; }));
    // B and C answered by themselves, each in its round's channel.
    CHECK(b.hand.has_value() && c.hand.has_value());
    if (b.hand && c.hand && row != nullptr)
    {
        CHECK_EQ(b.hand->channel, protocol::rollCallChannel("KC2G", row->round, 20));
        CHECK_EQ(c.hand->channel, protocol::rollCallChannel("G4XYZ", row->round, 4));
        CHECK_EQ(b.hand->tag, protocol::rollCallTag("W1AW", row->round));
    }
    bool collide = b.hand && c.hand && b.hand->channel == c.hand->channel;
    CHECK(!collide);    // not with these calls and this round
    // B's list has a row for W1AW's roll call, saying our Hand waits.
    const Message* theirs = theirRow(b);
    CHECK(theirs != nullptr && theirs->from == "W1AW" && theirs->answer == Message::Answer::Waiting);
    if (theirs != nullptr && b.hand)
    {
        CHECK_EQ(theirs->answerChannel, b.hand->channel);
        CHECK(rollCallLine(*theirs)
              == "W1AW called the roll: checking in by Hand (Hand channel " + std::to_string(b.hand->channel) + ")");
    }
    CHECK(rollRow(b) == nullptr);   // not ours
    raiseHands(all);
    settle(all, 2);
    // Once the Hand went, the row says so and stays (Spud, 2026-11-15).
    theirs = theirRow(b);
    CHECK(theirs != nullptr && theirs->answer == Message::Answer::Sent);
    CHECK(theirs != nullptr && rollCallLine(*theirs).find("W1AW called the roll: checked in by Hand") == 0);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done);
    if (!collide)
    {
        CHECK(hasHand(row, "KC2G") && hasHand(row, "G4XYZ"));
        CHECK(row != nullptr && row->hands.size() == 2);
        const broadcast::Station* s = a.stations.find("G4XYZ");
        CHECK(s != nullptr && s->handMs != 0 && s->locator == "IO91" && s->snrDb && *s->snrDb == 3.0);
        for (const Message::Hand& h : row->hands)
        {
            if (h.call == "G4XYZ") CHECK(h.narrow && h.theyHear && *h.theyHear == 9.0 && h.locator == "IO91");
        }
        CHECK(rollCallLine(*row).find("2 checked in by Hand") != std::string::npos);
    }
    CHECK(!b.notes.empty() && b.notes.back().find("W1AW's roll call") != std::string::npos);

    // Again: everyone answers every round, those already in too.
    CHECK(a.chat.canCallRoll());
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(b.hand.has_value() && c.hand.has_value());
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done);
}

// A roll call by Hand call (Data2G PRs #506 and #521), with WIDE Hands in
// a small net. A host that refuses the call: that round doesn't go, and
// the next may. A host that makes no calls calls no roll.
void testRollByCall()
{
    End a("W1AW", "FN31pr", 9.0);
    End b("KC2G", "FN20", -6.0);
    End c("G4XYZ", "IO91wm", 3.0, true);    // 500 Hz: 4 WIDE channels
    std::vector<End*> all{&a, &b, &c};
    for (End* e : all)
    {
        e->calls = true;
        e->probeAnswer = "OK";
    }
    up(all);
    CHECK(a.link.takesCalls() && b.link.hearsCalls());
    CHECK_EQ(c.link.wideHandChannels(), 4);
    // Nobody heard yet: a call all the same.
    CHECK(a.chat.canCallRoll());
    // B and C chat, their Hellos saying their hosts hear calls.
    CHECK(!b.chat.send("Evening all", "", now).empty());
    settle(all);
    CHECK(!c.chat.send("GE from London", "", now).empty());
    settle(all);
    CHECK(a.chat.canCallRoll() && a.chat.rollCallWide(now));

    a.lines.clear();
    b.lines.clear();
    size_t keyedBefore = keyed.size();
    CHECK(a.chat.checkIn("", now));
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->rollWide && row->rollChannels == 20);
    CHECK(row != nullptr && row->round != 0 && row->round <= 0xFFF);
    settle(all);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Listening);
    // One call keyed, no record: DUP with no S/N known.
    CHECK(keyed.size() == keyedBefore + 1 && keyed.back().by == &a && keyed.back().frames == 0);
    uint16_t round = row != nullptr ? row->round : 0;
    char want[64];
    std::snprintf(want, sizeof want, "HAND CALL 3.000 %d 20 %d DUP WIDE", protocol::rollCallTag("W1AW", round), round);
    CHECK(std::find(a.lines.begin(), a.lines.end(), std::string(want)) != a.lines.end());
    // B and C answered with WIDE Hands, each within its own width.
    CHECK(b.hand && b.hand->wide && c.hand && c.hand->wide);
    if (b.hand && c.hand)
    {
        CHECK_EQ(b.hand->channel, protocol::rollCallChannel("KC2G", round, 20));
        CHECK_EQ(c.hand->channel, protocol::rollCallChannel("G4XYZ", round, 4));
        CHECK_EQ(b.hand->tag, protocol::rollCallTag("W1AW", round));
    }
    CHECK(std::any_of(b.lines.begin(), b.lines.end(), [](const std::string& l) {
        return l.rfind("HAND SEND", 0) == 0 && l.size() > 5 && l.compare(l.size() - 5, 5, " WIDE") == 0;
    }));
    // The call holds B's own bursts till its Hands are over.
    CHECK(b.link.handsHold() > now);
    const Message* theirs = theirRow(b);
    CHECK(theirs != nullptr && theirs->from == "W1AW" && theirs->rollWide);
    bool collide = b.hand && c.hand && b.hand->channel == c.hand->channel;
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done);
    if (!collide) CHECK(hasHand(row, "KC2G") && hasHand(row, "G4XYZ"));

    // A host that refuses the call: that round doesn't go, and nothing
    // else does in its place.
    a.refuseCalls = true;
    a.lines.clear();
    size_t keyedNow = keyed.size();
    CHECK(a.chat.checkIn("", now));
    settle(all);
    row = rollRow(a);
    CHECK(row != nullptr && row->state == Message::State::NotSent && row->roll == Message::Roll::Done);
    if (row != nullptr) CHECK(row->answerWhy == "data2g-host refused the Hand call");
    CHECK(std::any_of(a.lines.begin(), a.lines.end(), [](const std::string& l) { return l.rfind("HAND CALL", 0) == 0; }));
    CHECK(std::none_of(a.lines.begin(), a.lines.end(), [](const std::string& l) { return l.rfind("HAND LISTEN", 0) == 0; }));
    CHECK_EQ(keyed.size(), keyedNow);
    // The next round tries again.
    a.refuseCalls = false;
    CHECK(a.chat.canCallRoll());
}

// A host before Data2G 1.0.0-beta4 makes no Hand calls, so it calls no
// roll: a plain check-in with a row that says why.
void testNoCallsNoRoll()
{
    End a("W1AW", "FN31pr", 9.0);
    End d("K1A", "FN42", 0.0);
    std::vector<End*> all{&a, &d};
    for (End* e : all) e->probeAnswer = "OK";
    d.calls = false;
    up(all);
    CHECK(!d.chat.canCallRoll());
    CHECK(d.chat.whyNoRollCall().find("makes no Hand calls: roll calls need Data2G 1.0.0-beta4") != std::string::npos);
    CHECK(d.chat.checkIn("", now));
    settle(all);
    const Message* row = rollRow(d);
    CHECK(row != nullptr && row->roll == Message::Roll::NoWindow);
    CHECK(std::none_of(d.lines.begin(), d.lines.end(), [](const std::string& l) { return l.rfind("HAND", 0) == 0 && l != "HAND CANCEL"; }));
    // Nor does its host hear A's call (no compatibility kept): D raises
    // no Hand, and A's round ends empty.
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(!d.hand.has_value());
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done && row->hands.empty());
}

void testWhoStaysQuiet()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    std::vector<End*> all{&a, &b};
    up(all);
    b.chat.checkIn("", now);
    settle(all);
    a.chat.send("Evening all", "", now);    // B's host shows Hands with it
    settle(all);

    // Answering turned off: no Hand.
    BroadcastChat::Settings s = b.chat.settings();
    s.answerRollCalls = false;
    b.chat.setSettings(s, b.chat.newestItem());
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(!b.hand);
    raiseHands(all);
    settle(all, 2);
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done && row->hands.empty());
    CHECK(rollCallLine(*row) == "Roll call: no Hands heard");
    // B still shows the roll call, and why it raised no Hand.
    const Message* theirs = theirRow(b);
    CHECK(theirs != nullptr && theirs->answer == Message::Answer::NotAnswered);
    CHECK(theirs != nullptr
          && rollCallLine(*theirs) == "W1AW called the roll: not answered, Check in by Hand is off in Settings");

    // A Hand whose call is in the wrong channel is a false decode.
    s.answerRollCalls = true;
    b.chat.setSettings(s, b.chat.newestItem());
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(b.hand.has_value());
    row = rollRow(a);
    if (b.hand && row != nullptr)
    {
        int wrong = (protocol::rollCallChannel("KC2G", row->round, 40) + 1) % 40;
        if (protocol::rollCallChannel("KC2G", row->round, 8) == wrong) wrong = (wrong + 1) % 40;
        b.hand->channel = wrong;
    }
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done && row->hands.empty());
}

// The band and the dial follow the roll on both ends' rows, and the
// stations heard there carry them (issue #234).
void testDialOnTheLine()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    std::vector<End*> all{&a, &b};
    for (End* e : all)
    {
        e->chat.setDial(14105000);
        e->stations.setDial(14105000);
    }
    up(all);
    b.chat.checkIn("", now);
    settle(all);
    a.chat.send("Evening all", "", now);
    settle(all);
    CHECK(a.chat.checkIn("", now));
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->dialHz == 14105000);
    if (row != nullptr) CHECK(rollCallLine(*row).find("calling the roll on 20 m at 14.105 MHz (") != std::string::npos);
    settle(all);
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && rollCallLine(*row).find("Roll call on 20 m at 14.105 MHz: 1 checked in by Hand: KC2G") == 0);
    const Message* theirs = theirRow(b);
    CHECK(theirs != nullptr
          && rollCallLine(*theirs).find("W1AW called the roll on 20 m at 14.105 MHz: checked in by Hand") == 0);
    const broadcast::Station* kc2g = a.stations.find("KC2G");
    CHECK(kc2g != nullptr && kc2g->dialHz == 14105000);
    if (kc2g != nullptr)
    {
        CHECK_EQ(a.stations.cell(*kc2g, broadcast::Column::Band, now), std::string("20 m"));
        CHECK_EQ(a.stations.cell(*kc2g, broadcast::Column::Frequency, now), std::string("14.105 MHz"));
    }

    // With no rig the lines are as before.
    a.chat.setDial(std::nullopt);
    CHECK(a.chat.checkIn("", now));
    settle(all);
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && row->dialHz == 0 && rollCallLine(*row).find("Roll call: ") == 0);
}

void testHashedCall()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G/P", "FN20", -6.0);
    std::vector<End*> all{&a, &b};
    up(all);
    b.chat.checkIn("", now);    // A hears KC2G/P's call, so its hash can be put back
    settle(all);
    a.chat.send("Evening all", "", now);
    settle(all);
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(b.hand.has_value());
    raiseHands(all);
    settle(all, 2);
    CHECK(hasHand(rollRow(a), "KC2G/P"));

    // A call never heard comes as its hash, in words.
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->hands.size() == 1);
    if (row != nullptr && row->hands.size() == 1)
    {
        Message m = *row;
        m.hands[0].call.clear();
        m.hands[0].hash = 0x1a2b3c;
        CHECK(rollCallLine(m).find("a call we haven't heard (#1a2b3c)") != std::string::npos);
    }
}

void testOneHandAtATime()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    End c("G4XYZ", "IO91", 3.0);
    std::vector<End*> all{&a, &b, &c};
    up(all);
    for (End* e : all)
    {
        e->chat.send("Evening all", "", now);
        settle(all);
    }
    // A and C call the roll together: B's Hand for A waits, so C's goes
    // unanswered, and the status bar says why.
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(b.hand.has_value() && b.hand->tag == protocol::rollCallTag("W1AW", rollRow(a)->round));
    // C heard A's call, so its own waits until A's Hands are over rather
    // than going over them (Spud's report, 2026-12-04); then B answers it.
    CHECK(c.chat.checkIn("", now));
    settle(all);
    CHECK(b.hand && b.hand->tag == protocol::rollCallTag("W1AW", rollRow(a)->round));
    CHECK(rollRow(c) != nullptr && rollRow(c)->roll == Message::Roll::Calling);
    CHECK(!c.window || !c.window->open);
    raiseHands(all);
    CHECK(hasHand(rollRow(a), "KC2G"));
    settle(all);
    CHECK(b.hand && b.hand->tag == protocol::rollCallTag("G4XYZ", rollRow(c)->round));
}

void testNotInARagchew()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    std::vector<End*> all{&a, &b};
    up(all);
    b.chat.checkIn("", now);
    settle(all);
    a.chat.send("Evening all", "", now);
    settle(all);
    // B is in a session with someone else.
    CHECK(b.link.call("JA1RT", now));
    settle(all);
    b.say("CONNECTED KC2G JA1RT 2300\r");
    settle(all);
    CHECK(b.link.sessionState() == HostLink::SessionState::Connected);
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(!b.hand);
}

// A host that says at once it does Hands (OK to HAND CANCEL as the link
// comes up) takes a roll call before any burst has been heard (issue #263:
// a fresh start on a quiet band sent a plain check-in, with no row).
void testRollCallBeforeAnyBurst()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    a.probeAnswer = "OK";
    b.probeAnswer = "OK";
    std::vector<End*> all{&a, &b};
    // Before the link is up the reason is the link, not PR #146.
    CHECK(a.chat.whyNoRollCall().find("connected") != std::string::npos);
    up(all);
    CHECK(a.link.handsSeen() && !a.link.handsMissing());
    CHECK(a.chat.canCallRoll());
    CHECK(a.chat.checkIn("", now));
    settle(all);
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->rollChannels == 20 && row->roll == Message::Roll::Listening);
    CHECK(b.hand.has_value());
    raiseHands(all);
    settle(all, 2);
    CHECK(hasHand(rollRow(a), "KC2G"));
}

// A station that heard a roll call and isn't answering it holds its own
// bursts, chat too, until the Hands are over (Spud's report, 2026-12-04:
// a line went over the squeals and net control heard none).
void testChatWaitsForHands()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    End c("K7MHI", "CN85", -3.0);
    BroadcastChat::Settings quiet = c.chat.settings();
    quiet.answerRollCalls = false;
    c.chat.setSettings(quiet, now);
    std::vector<End*> all{&a, &b, &c};
    up(all);
    for (End* e : all)
    {
        CHECK(!e->chat.send("Evening all", "", now).empty());
        settle(all);
    }
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(b.hand.has_value() && !c.hand.has_value());
    CHECK(a.window.has_value() && a.window->open);
    uint64_t opened = a.window ? a.window->openMs : now;
    uint64_t slotEnds = opened + (uint64_t)std::ceil((3.0 + link::HAND_SECONDS + link::HAND_SEARCH_S) * 1000.0);
    CHECK(!c.chat.send("Anyone on?", "", now).empty());
    while (now + 500 <= slotEnds + 900)
    {
        now += 500;
        step(all);
    }
    raiseHands(all, false);
    CHECK(hasHand(rollRow(a), "KC2G"));
    bool cKeyed = false;
    for (const Keyed& k : keyed)
    {
        if (k.by != &c || k.atMs <= opened) continue;
        CHECK(k.atMs >= slotEnds);
        cKeyed = true;
    }
    CHECK(cKeyed);      // and its line went once they were over
}

// No roll call from a ragchew: Data2G keeps the session's bursts going
// through a Hand window, ours and the partner's (Spud's report,
// 2026-12-04). A check-in there is a plain Hello, and the note says why.
void testNoRollCallFromARagchew()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    std::vector<End*> all{&a, &b};
    up(all);
    CHECK(!b.chat.send("Evening all", "", now).empty());
    settle(all);
    CHECK(a.chat.canCallRoll());
    CHECK(a.link.call("JA1RT", now));
    settle(all);
    a.say("CONNECTED W1AW JA1RT 2300\r");
    settle(all);
    CHECK(a.link.sessionState() == HostLink::SessionState::Connected);
    CHECK(a.chat.whyNoRollCall().find("ragchew") != std::string::npos);
    size_t before = a.lines.size();
    CHECK(a.chat.checkIn("", now));
    settle(all);
    for (size_t i = before; i < a.lines.size(); i++) CHECK(a.lines[i].compare(0, 11, "HAND LISTEN") != 0);
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::NoWindow && row->answerWhy.find("ragchew") != std::string::npos);
}

// A Hand call the host couldn't send in 30 s (the channel busy) never
// went: HAND END EXPIRED, and the row says it didn't go. The next goes.
void testCallThatNeverWent()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    std::vector<End*> all{&a, &b};
    up(all);
    b.chat.send("Evening all", "", now);
    settle(all);

    a.holdBursts = true;
    a.lines.clear();
    CHECK(a.chat.checkIn("", now));
    settle(all);
    CHECK(std::count_if(a.lines.begin(), a.lines.end(), [](const std::string& l) { return l.rfind("HAND CALL ", 0) == 0; })
          == 1);
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Calling);
    CHECK(!b.hand.has_value());
    now += 30500;
    a.window.reset();
    a.say("HAND END EXPIRED\r");
    settle(all);
    row = rollRow(a);
    CHECK(row != nullptr && row->state == Message::State::NotSent && row->roll == Message::Roll::Done);
    if (row != nullptr) CHECK_EQ(rollCallLine(*row), std::string("Your check-in and roll call didn't go"));
    CHECK(a.chat.canCallRoll());

    a.holdBursts = false;
    CHECK(a.chat.checkIn("", now));
    settle(all);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Listening);
    CHECK(b.hand.has_value());
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done && hasHand(row, "KC2G"));
}

} // namespace

// A station that lost a line says so by Hand after the seal, and the
// parity comes with no request burst (docs/PROTOCOL.md, "Repairs by Hand").
void testRepairsByHand()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    a.seals.setSealText(true);
    std::vector<End*> all{&a, &b};
    up(all);
    CHECK(!b.chat.send("Evening all", "", now).empty());    // A's host shows Hands with it
    settle(all);
    CHECK(a.link.handsSeen());
    CHECK(!a.chat.send("Heard by A only", "", now).empty());
    b.deaf = true;
    settle(all);
    b.deaf = false;
    CHECK(!a.chat.send("Heard by both", "", now).empty());
    settle(all);
    // With nothing more of ours to ride in, the seal goes alone once we
    // have been quiet RIDE_QUIET_MS, with its round and a window.
    for (int i = 0; i < (int)(Seals::RIDE_QUIET_MS / 1000) + 10 && !b.hand; i++)
    {
        now += 1000;
        step(all);
    }
    CHECK(b.hand.has_value());
    CHECK(a.window.has_value());
    if (b.hand)
    {
        std::optional<protocol::RepairHand> hand = protocol::unpackRepairHand(b.hand->payload);
        CHECK(hand.has_value() && hand->call == "KC2G" && hand->itemsWant >= 1 && hand->piecesWant == 0);
        if (a.window) CHECK_EQ(b.hand->tag, a.window->tag);
    }
    raiseHands(all);
    CHECK_EQ(a.seals.handsHeard(), (size_t)1);
    // The round goes a listening window after the Hands, for the requests
    // by burst that wait for them.
    for (int i = 0; i < 90; i++)
    {
        now += 1000;
        step(all);
    }
    // The line came back from parity, and B sent no request.
    bool back = std::any_of(b.chat.messages().begin(), b.chat.messages().end(),
                            [](const Message& m) { return m.text == "Heard by A only"; });
    CHECK(back);
    CHECK_EQ(b.seals.requestsSent(), (size_t)0);
    CHECK(a.seals.paritySent() >= 1);
}

// A seal's second round by Hand call (Data2G PR #506): the repair B
// asked for by Hand is lost, and the round ends with a call in place of
// the seal's copy; B asks again by WIDE Hand in its window, with no
// request burst, and the line comes back.
void testSecondRoundByCall()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    a.seals.setSealText(true);
    std::vector<End*> all{&a, &b};
    for (End* e : all)
    {
        e->calls = true;
        e->probeAnswer = "OK";
    }
    up(all);
    CHECK(!b.chat.send("Evening all", "", now).empty());
    settle(all);
    CHECK(a.chat.netHearsCalls(now));
    CHECK(!a.chat.send("Heard by A only", "", now).empty());
    b.deaf = true;
    settle(all);
    b.deaf = false;
    CHECK(!a.chat.send("Heard by both", "", now).empty());
    settle(all);
    for (int i = 0; i < (int)(Seals::RIDE_QUIET_MS / 1000) + 10 && !b.hand; i++)
    {
        now += 1000;
        step(all);
    }
    CHECK(b.hand.has_value() && !b.hand->wide);    // the seal's own round: a record's window
    // B loses the first repair.
    int lost = 0;
    b.lose = [&lost](const protocol::Record& r) { return r.as<protocol::ItemParity>() != nullptr && lost++ == 0; };
    raiseHands(all);
    a.lines.clear();
    for (int i = 0; i < 90 && !b.hand; i++)
    {
        now += 1000;
        step(all);
    }
    CHECK(lost >= 1);
    // The round ended with a call, WIDE, kind 1 and the seal's number.
    bool called = std::any_of(a.lines.begin(), a.lines.end(), [](const std::string& l) {
        return l.rfind("HAND CALL 3.000 ", 0) == 0 && l.size() > 5 && l.compare(l.size() - 5, 5, " WIDE") == 0;
    });
    CHECK(called);
    CHECK(b.hand.has_value() && b.hand && b.hand->wide);
    raiseHands(all);
    CHECK_EQ(a.seals.handsHeard(), (size_t)2);
    for (int i = 0; i < 90; i++)
    {
        now += 1000;
        step(all);
    }
    bool back = std::any_of(b.chat.messages().begin(), b.chat.messages().end(),
                            [](const Message& m) { return m.text == "Heard by A only"; });
    CHECK(back);
    CHECK_EQ(b.seals.requestsSent(), (size_t)0);
}

// On the floor (an FSK mode, one frame a burst) the seal carries its round
// in its own record, so the seal still opens a Hand window and the lost
// line comes back by parity with no request burst.
void testRepairsByHandOnTheFloor()
{
    const std::string floor = "fsk16r25-r1/3";
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    a.seals.setSealText(true);
    std::vector<End*> all{&a, &b};
    up(all);
    CHECK(!b.chat.send("Evening all", "", now).empty());    // A's host shows Hands with it
    settle(all);
    CHECK(a.link.handsSeen());
    CHECK(!a.chat.send("Heard by A only", floor, now).empty());
    b.deaf = true;
    settle(all);
    b.deaf = false;
    CHECK(!a.chat.send("Heard by both", floor, now).empty());
    settle(all);
    size_t keyedBefore = keyed.size();
    for (int i = 0; i < (int)(Seals::RIDE_QUIET_MS / 1000) + 10 && !b.hand; i++)
    {
        now += 1000;
        step(all);
    }
    CHECK(b.hand.has_value());
    CHECK(a.window.has_value());
    // The seal's keying: one frame, the Seal with its round.
    const Keyed* sealKeying = nullptr;
    for (size_t i = keyedBefore; i < keyed.size(); i++)
    {
        if (keyed[i].by == &a && keyed[i].has(protocol::RecordType::Seal)) sealKeying = &keyed[i];
    }
    CHECK(sealKeying != nullptr);
    if (sealKeying != nullptr)
    {
        CHECK_EQ(sealKeying->frames, (size_t)1);
        CHECK(sealKeying->types == (std::vector<protocol::RecordType>{protocol::RecordType::Seal}));
        CHECK(sealKeying->round);
    }
    raiseHands(all);
    CHECK_EQ(a.seals.handsHeard(), (size_t)1);
    for (int i = 0; i < 120; i++)
    {
        now += 1000;
        step(all);
    }
    bool back = std::any_of(b.chat.messages().begin(), b.chat.messages().end(),
                            [](const Message& m) { return m.text == "Heard by A only"; });
    CHECK(back);
    CHECK_EQ(b.seals.requestsSent(), (size_t)0);
}

// A seal whose round asks for WIDE Hands (channels 41 to 60), which no
// Ragtime sends yet but every one from 1.0 answers in kind; one whose
// channels are past those is answered by burst.
void testSealRoundWide()
{
    for (int channels : {60, 61})
    {
        End a("W1AW", "FN31", 9.0);
        End b("KC2G", "FN20", -6.0);
        a.seals.setSealText(true);
        a.alter = [channels](protocol::Record& r) {
            protocol::Seal* seal = r.as<protocol::Seal>();
            if (seal != nullptr && seal->round) seal->round->channels = (uint8_t)channels;
        };
        std::vector<End*> all{&a, &b};
        up(all);
        CHECK(!b.chat.send("Evening all", "", now).empty());
        settle(all);
        b.deaf = true;
        CHECK(!a.chat.send("Heard by A only", "", now).empty());
        settle(all);
        b.deaf = false;
        CHECK(!a.chat.send("Heard by both", "", now).empty());
        settle(all);
        std::optional<End::Hand> hand;
        for (int i = 0; i < 600 && !hand && b.seals.requestsSent() == 0; i++)
        {
            now += 1000;
            step(all);
            hand = b.hand;
        }
        if (channels == 60)
        {
            CHECK(hand && hand->wide && hand->channel == protocol::repairChannel("KC2G", 1, 20));
            CHECK_EQ(b.seals.requestsSent(), (size_t)0);
        }
        else
        {
            CHECK(!hand);
            CHECK(b.seals.requestsSent() > 0);
        }
    }
}

// A seal over chat, due after a quiet minute, waits for our next line and
// rides in its burst with its round and window, listing only the
// lines before it; the line it rides with stays open to a fix until its
// own seal.
void testSealRidesNextLine()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    a.seals.setSealText(true);
    std::vector<End*> all{&a, &b};
    up(all);
    CHECK(!b.chat.send("Evening all", "", now).empty());
    settle(all);
    CHECK(!a.chat.send("Heard by A only", "", now).empty());
    b.deaf = true;
    settle(all);
    b.deaf = false;
    CHECK(!a.chat.send("Heard by both", "", now).empty());
    settle(all);
    for (int i = 0; i < (int)(Seals::QUIET_MS / 1000) + 20; i++)
    {
        now += 1000;
        step(all);
    }
    // Due, but nothing of ours has gone: it waits.
    CHECK_EQ(a.seals.sealsSent(), (size_t)0);
    CHECK(a.seals.sealRiding(now));
    size_t keyedBefore = keyed.size();
    std::vector<uint64_t> next = a.chat.send("And one more", "", now);
    CHECK(!next.empty());
    settle(all);
    CHECK_EQ(a.seals.sealsSent(), (size_t)1);
    CHECK(keyed.size() == keyedBefore + 1);
    if (keyed.size() == keyedBefore + 1)
    {
        CHECK(keyed.back().has(protocol::RecordType::Text));
        CHECK(keyed.back().has(protocol::RecordType::Seal));
        CHECK(keyed.back().round);
    }
    CHECK(a.window.has_value());
    CHECK(b.hand.has_value());
    const Message* line = next.empty() ? nullptr : a.chat.find(next[0]);
    CHECK(line != nullptr && a.seals.draft(line->seq, line->time));
    raiseHands(all);
    CHECK_EQ(a.seals.handsHeard(), (size_t)1);
    for (int i = 0; i < 90; i++)
    {
        now += 1000;
        step(all);
    }
    bool back = std::any_of(b.chat.messages().begin(), b.chat.messages().end(),
                            [](const Message& m) { return m.text == "Heard by A only"; });
    CHECK(back);
    CHECK_EQ(b.seals.requestsSent(), (size_t)0);
    // Nothing more of ours: the last line's seal goes alone after
    // RIDE_QUIET_MS.
    for (int i = 0; i < (int)(Seals::RIDE_QUIET_MS / 1000) + 10 && a.seals.sealsSent() < 2; i++)
    {
        now += 1000;
        step(all);
    }
    CHECK_EQ(a.seals.sealsSent(), (size_t)2);
}

// Issue #185: a file's seal with a Hand window, in a mode whose listening
// window (3 one-codeword bursts and 4 s) ends before the Hand window
// does. The Hands are the round's requests, so the seal isn't sent again
// into the host's hold while they are still to come; the repair round
// follows the window at once; and the station that asked by Hand sends no
// request burst as well.
void testHandWindowOutlastsListening()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    a.withFiles();
    b.withFiles();
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "ragtime-roll-call-test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "voice");
    b.files->setAutoVoice((dir / "voice").string(), 64 * 1024);
    std::vector<End*> all{&a, &b};
    up(all);
    CHECK(!b.chat.send("Evening all", "", now).empty());    // A's host shows Hands with it
    settle(all);
    CHECK(a.link.handsSeen());
    link::ModeInfo mode = broadcast::findMode(a.link.modes(), "qpsk-r1/3");
    uint64_t listening = broadcast::listeningWindowMs(mode);
    uint64_t handWindow = (uint64_t)((3.0 + link::HAND_SECONDS + link::HAND_SEARCH_S) * 1000.0);
    CHECK(listening < handWindow);

    // B loses one piece of the clip the first time it goes.
    auto lost = std::make_shared<bool>(false);
    b.lose = [lost](const protocol::Record& r) {
        const protocol::FilePiece* p = r.as<protocol::FilePiece>();
        if (p == nullptr || p->index != 1 || *lost) return false;
        *lost = true;
        return true;
    };
    std::filesystem::path clip = dir / "hello.sot";
    {
        std::ofstream out(clip, std::ios::binary);
        for (int i = 0; i < 900; i++) out.put((char)(i * 37 + 11));
    }
    std::string error;
    CHECK(a.files->send(clip.string(), "qpsk-r1/3", now, error, false, true) != 0);
    auto sealsFromA = [&]() {
        return std::count_if(b.heard.begin(), b.heard.end(), [](const std::pair<uint64_t, protocol::Record>& h) {
            return h.second.header.callsign == "W1AW" && h.second.as<protocol::Seal>() != nullptr;
        });
    };
    for (int i = 0; i < 120 && !b.hand; i++)
    {
        now += 500;
        step(all);
    }
    // The seal went with its round, and B answers by Hand.
    CHECK(b.hand.has_value());
    CHECK(a.window.has_value() && a.window->open);
    CHECK_EQ(sealsFromA(), (long)1);
    // Both rode in the clip's last burst, after its pieces, not in a
    // keying of their own.
    {
        uint64_t sealAt = 0;
        bool round = false, piece = false;
        for (const auto& h : b.heard)
        {
            if (h.second.header.callsign == "W1AW" && h.second.as<protocol::Seal>() != nullptr) sealAt = h.first;
        }
        for (const auto& h : b.heard)
        {
            if (h.second.header.callsign != "W1AW" || h.first != sealAt) continue;
            const protocol::Seal* seal = h.second.as<protocol::Seal>();
            round = round || (seal != nullptr && seal->round && !seal->again);
            piece = piece || h.second.as<protocol::FilePiece>() != nullptr;
        }
        CHECK(sealAt != 0 && round && piece);
    }

    // The host holds A's bursts while the window is open (Data2G's holds),
    // to its end: nothing of A's should be waiting for it there.
    a.holdBursts = true;
    for (uint64_t t = 0; t < handWindow + 400; t += 500)
    {
        now += 500;
        step(all);
    }
    CHECK(a.heldKiss.empty());
    CHECK(a.link.outgoing().empty());
    raiseHands(all, false);
    a.holdBursts = false;
    CHECK_EQ(a.seals.handsHeard(), (size_t)1);
    size_t from = b.heard.size();
    for (int i = 0; i < 120; i++)
    {
        now += 500;
        step(all);
    }
    // The repair came straight after the window, its parity ahead of the
    // seal, and B never asked by burst.
    const protocol::Record* first = nullptr;
    for (size_t i = from; i < b.heard.size() && first == nullptr; i++)
    {
        if (b.heard[i].second.header.callsign == "W1AW") first = &b.heard[i].second;
    }
    CHECK(first != nullptr && first->as<protocol::FilePiece>() != nullptr);
    CHECK_EQ(b.seals.requestsSent(), (size_t)0);
    bool saved = false;
    for (const broadcast::BroadcastFile& f : b.files->files(now))
        saved = saved || (!f.outgoing && f.state == broadcast::BroadcastFile::State::Saved);
    CHECK(saved);
    std::filesystem::remove_all(dir);
}

// A station that can't answer a seal's round by Hand (here it lacks an
// earlier seal, which a Hand can't name) asks by burst: not over the
// Hands, but after their window, in a listening window there; and the
// seal's sender is still listening then.
void testRequestWaitsForHands()
{
    End a("W1AW", "FN31", 9.0);
    End b("KC2G", "FN20", -6.0);
    End c("K7MHI", "CN85", -3.0);
    a.seals.setSealText(true);
    a.withFiles();
    b.withFiles();
    c.withFiles();
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "ragtime-roll-call-test-2";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "voice");
    b.files->setAutoVoice((dir / "voice").string(), 64 * 1024);
    // C never hears A's first seal, so A's second names one it lacks.
    c.lose = [](const protocol::Record& r) {
        const protocol::Seal* s = r.as<protocol::Seal>();
        return s != nullptr && r.header.callsign == "W1AW" && s->number == 1;
    };
    std::vector<End*> all{&a, &b, &c};
    up(all);
    CHECK(!b.chat.send("Evening all", "", now).empty());    // A's host shows Hands with it
    settle(all);
    CHECK(!a.chat.send("A line for the net", "", now).empty());
    for (int i = 0; i < (int)(Seals::RIDE_QUIET_MS / 1000) + 30; i++)
    {
        now += 1000;
        step(all);
    }
    CHECK(a.seals.sealsSent() >= 1);
    raiseHands(all);    // the first seal's window, with no Hands
    settle(all);

    // B loses one piece of the clip the first time it goes, so it answers
    // the round by Hand.
    auto lost = std::make_shared<bool>(false);
    b.lose = [lost](const protocol::Record& r) {
        const protocol::FilePiece* p = r.as<protocol::FilePiece>();
        if (p == nullptr || p->index != 1 || *lost) return false;
        *lost = true;
        return true;
    };
    std::filesystem::path clip = dir / "hello.sot";
    {
        std::ofstream out(clip, std::ios::binary);
        for (int i = 0; i < 900; i++) out.put((char)(i * 37 + 11));
    }
    std::string error;
    CHECK(a.files->send(clip.string(), "qpsk-r1/3", now, error, false, true) != 0);
    size_t cRequests = c.seals.requestsSent();
    for (int i = 0; i < 120 && !b.hand; i++)
    {
        now += 500;
        step(all);
    }
    CHECK(b.hand.has_value());
    CHECK(a.window.has_value() && a.window->open);
    uint64_t opened = a.window ? a.window->openMs : now;
    // What C sent before the window (it may ask for the first seal by
    // its line, three minutes on) is not over the Hands.
    size_t cAtOpen = c.seals.requestsSent();
    uint64_t slotEnds = opened + (uint64_t)((3.0 + link::HAND_SECONDS + link::HAND_SEARCH_S) * 1000.0);
    while (now + 500 < slotEnds)
    {
        now += 500;
        step(all);
    }
    // C kept quiet over the Hands, so B's came through.
    CHECK_EQ(c.seals.requestsSent(), cAtOpen);
    while (now + 500 <= slotEnds + 400)
    {
        now += 500;
        step(all);
    }
    raiseHands(all, false);
    CHECK_EQ(a.seals.handsHeard(), (size_t)1);
    size_t heardBefore = a.seals.requestsHeard();
    for (int i = 0; i < 120; i++)
    {
        now += 500;
        step(all);
    }
    // C asked after the window, and A took it into the round.
    CHECK(c.seals.requestsSent() > cRequests);
    CHECK(a.seals.requestsHeard() > heardBefore);
    for (const Keyed& k : keyed)
    {
        if (k.by == &c && k.atMs > opened) CHECK(k.atMs >= slotEnds);
    }
    bool saved = false;
    for (const broadcast::BroadcastFile& f : b.files->files(now))
        saved = saved || (!f.outgoing && f.state == broadcast::BroadcastFile::State::Saved);
    CHECK(saved);
    std::filesystem::remove_all(dir);
}

void testRepairHandPayload()
{
    protocol::RepairHand hand;
    hand.call = "KC2G";
    hand.snr = -14.0;
    hand.itemsWant = 3;
    hand.piecesWant = 40;
    hand.file = 2;
    uint64_t payload = protocol::packRepairHand(hand);
    std::optional<protocol::RepairHand> back = protocol::unpackRepairHand(payload);
    CHECK(back.has_value());
    if (back)
    {
        CHECK(back->call == "KC2G" && back->snr && *back->snr == -14.0);
        CHECK(back->itemsWant == 3 && back->piecesWant == 40 && back->file == 2);
    }
    // Not a roll call's Hand, nor the other way round.
    CHECK(!protocol::unpackHand(payload).has_value());
    protocol::HandCheckIn checkIn;
    checkIn.call = "KC2G";
    CHECK(!protocol::unpackRepairHand(protocol::packHand(checkIn)).has_value());
    // A tag of its own: seed 1, where a roll call's is 0.
    bool differs = false;
    for (uint16_t round = 1; round < 20; round++)
        differs = differs || protocol::repairTag("W1AW", round) != protocol::rollCallTag("W1AW", round);
    CHECK(differs);
    // The round rides in the seal itself, both ways.
    protocol::Seal seal;
    seal.number = 77;
    seal.firstItem = 3;
    seal.items.push_back(protocol::Digest{1});
    seal.round = protocol::SealHands{30, 20};
    protocol::Record record;
    record.header.callsign = "W1AW";
    record.header.seq = 5;
    record.header.time = 1792627200;
    record.body = seal;
    std::vector<protocol::Record> decoded;
    protocol::decodeFrame(protocol::encodeFrame({record}), decoded);
    const protocol::Seal* got = decoded.size() == 1 ? decoded[0].as<protocol::Seal>() : nullptr;
    CHECK(got != nullptr && got->number == 77 && got->round && got->round->channels == 20
          && got->round->delayTenths == 30);
}

// A 2400 Hz caller calling roll (20 WIDE) with a responder whose data2g-host
// was started with --kiss-bw 500 (narrow switch off, MODES lists 500 Hz only):
// the responder stays inside 500 Hz (WIDE channels 0..3) and marks narrow=true,
// and its own roll call stays inside 500 Hz (8 channels, not WIDE).
void testRollByCallWithKissBw500()
{
    End a("W1AW", "FN31pr", 9.0);
    End c("G4XYZ", "IO91wm", 3.0);
    c.kissBw500 = true;
    std::vector<End*> all{&a, &c};
    for (End* e : all)
    {
        e->calls = true;
        e->probeAnswer = "OK";
    }
    up(all);
    CHECK_EQ(a.link.handChannels(), 40);
    CHECK_EQ(a.link.wideHandChannels(), 20);
    CHECK_EQ(c.link.handChannels(), 8);
    CHECK_EQ(c.link.wideHandChannels(), 4);

    CHECK(a.chat.checkIn("", now));
    settle(all);
    const Message* row = rollRow(a);
    CHECK(row != nullptr && row->rollWide && row->rollChannels == 20);
    uint16_t round = row != nullptr ? row->round : 0;
    CHECK(c.hand.has_value() && c.hand->wide);
    if (c.hand)
    {
        CHECK_EQ(c.hand->channel, protocol::rollCallChannel("G4XYZ", round, 4));
        CHECK(c.hand->channel >= 0 && c.hand->channel < 4);
        std::optional<protocol::HandCheckIn> unpacked = protocol::unpackHand(c.hand->payload);
        CHECK(unpacked.has_value() && unpacked->narrow);
    }
    raiseHands(all);
    settle(all, 2);
    row = rollRow(a);
    CHECK(row != nullptr && row->roll == Message::Roll::Done && hasHand(row, "G4XYZ"));
    if (row != nullptr)
    {
        for (const Message::Hand& h : row->hands)
        {
            if (h.call == "G4XYZ") CHECK(h.narrow);
        }
    }

    // Calling roll from the --kiss-bw 500 host stays inside 500 Hz (8 NARROW).
    c.lines.clear();
    CHECK(c.chat.checkIn("", now));
    settle(all);
    const Message* cRow = rollRow(c);
    CHECK(cRow != nullptr && !cRow->rollWide && cRow->rollChannels == 8);
    raiseHands(all);
    settle(all, 2);
}

// Another command client set BW500 on data2g-host while Ragtime has narrow off:
// HAND SEND on a channel outside 0..3 (WIDE) gets WRONG, so BroadcastChat
// retries once inside 500 Hz (0..3, narrow=true) and the 2400 Hz caller accepts
// it.
void testRollByCallRetriesExternalBw500()
{
    End a("W1AW", "FN31pr", 9.0);
    End b("KC2G", "FN20", -6.0);
    b.externalBw500 = true;
    std::vector<End*> all{&a, &b};
    for (End* e : all)
    {
        e->calls = true;
        e->probeAnswer = "OK";
    }
    up(all);

    // Advance rounds until KC2G's mod-20 channel lands outside 0..3 so the
    // first HAND SEND is refused and the 500 Hz retry runs.
    bool retried = false;
    for (int tries = 0; tries < 20 && !retried; tries++)
    {
        b.lines.clear();
        b.notes.clear();
        CHECK(a.chat.checkIn("", now));
        settle(all);
        const Message* row = rollRow(a);
        CHECK(row != nullptr && row->rollWide && row->rollChannels == 20);
        uint16_t round = row != nullptr ? row->round : 0;
        int wideCh = protocol::rollCallChannel("KC2G", round, 20);
        int narrowCh = protocol::rollCallChannel("KC2G", round, 4);

        CHECK(b.hand.has_value() && b.hand->wide);
        if (wideCh >= 4)
        {
            retried = true;
            // Two HAND SEND lines went out: the refused wide channel, then the
            // 500 Hz retry.
            size_t sends = 0;
            for (const std::string& l : b.lines)
                if (l.rfind("HAND SEND ", 0) == 0) sends++;
            CHECK_EQ(sends, (size_t)2);
            if (b.hand)
            {
                CHECK_EQ(b.hand->channel, narrowCh);
                std::optional<protocol::HandCheckIn> unpacked = protocol::unpackHand(b.hand->payload);
                CHECK(unpacked.has_value() && unpacked->narrow);
            }
            const Message* theirs = theirRow(b);
            CHECK(theirs != nullptr && theirs->answer == Message::Answer::Waiting && theirs->answerChannel == narrowCh);
        }
        raiseHands(all);
        settle(all, 2);
        row = rollRow(a);
        CHECK(row != nullptr && row->roll == Message::Roll::Done && hasHand(row, "KC2G"));
    }
    CHECK(retried);

    // If the host refuses HAND SEND unconditionally, retry at most once and
    // settle as Refused.
    b.refuseHands = true;
    b.lines.clear();
    b.notes.clear();
    CHECK(a.chat.checkIn("", now));
    settle(all);
    size_t sends = 0;
    for (const std::string& l : b.lines)
        if (l.rfind("HAND SEND ", 0) == 0) sends++;
    CHECK(sends >= 1 && sends <= 2);
    CHECK(!b.hand.has_value());
    const Message* refused = theirRow(b);
    CHECK(refused != nullptr && refused->answer == Message::Answer::Refused);
    CHECK(!b.notes.empty() && b.notes.back().find("wouldn't send our Hand") != std::string::npos);
    raiseHands(all);
    settle(all, 2);
}

int main()
{
    testStandardCalls();
    testSquares();
    testHandPayload();
    testChannels();
    testCheckInCallsTheRoll();
    testWhoStaysQuiet();
    testDialOnTheLine();
    testHashedCall();
    testOneHandAtATime();
    testNotInARagchew();
    testRollCallBeforeAnyBurst();
    testChatWaitsForHands();
    testNoRollCallFromARagchew();
    testCallThatNeverWent();
    testRepairHandPayload();
    testRepairsByHand();
    testRepairsByHandOnTheFloor();
    testSealRoundWide();
    testSealRidesNextLine();
    testHandWindowOutlastsListening();
    testRequestWaitsForHands();
    testRollByCall();
    testNoCallsNoRoll();
    testSecondRoundByCall();
    testRollByCallWithKissBw500();
    testRollByCallRetriesExternalBw500();
    return ragtime_test::finish();
}
