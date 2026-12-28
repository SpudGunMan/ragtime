// Two Stations on fake data2g-hosts, for what the phone's chat shows and
// does beside the words: the badge on a line, by its state and its seal;
// reactions, given, heard, taken back and refused; a ping and its pong;
// and what Globus needs, the stations' locators and our own.
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "ragtime/client/Station.h"
#include "ragtime/client/View.h"
#include "ragtime/json/Json.h"
#include "ragtime/protocol/Reactions.h"
#include "Check.h"
#include "FakeHost.h"
#include "Phone.h"

using namespace ragtime;
using namespace ragtime_test;

namespace
{
template <typename Done>
bool run(FakeAir& air, std::vector<Phone*> phones, Done done, int steps = 6000)
{
    for (int i = 0; i < steps; i++)
    {
        if (done()) return true;
        air.step(1);
        for (Phone* p : phones) p->pump();
        now += 10;
    }
    return done();
}

json::Value shown(const Phone& p)
{
    json::Value v;
    std::string error;
    CHECK(json::parse(p.client.snapshot(now), v, &error));
    return v;
}

// The broadcast line that says text, or an empty object.
json::Value line(const Phone& p, const std::string& text)
{
    const json::Value all = shown(p);
    for (const json::Value& row : all.arrayAt("broadcast")->items)
        if (row.stringAt("text") && row.stringAt("text")->find(text) != std::string::npos) return row;
    return json::Value::object();
}

std::string badge(const Phone& p, const std::string& text)
{
    const json::Value row = line(p, text);
    return row.stringAt("badge") ? *row.stringAt("badge") : "no row";
}

std::string id(const json::Value& row) { return std::to_string((uint64_t)row.numberAt("id").value_or(0)); }

json::Value station(const Phone& p, const std::string& call)
{
    const json::Value all = shown(p);
    for (const json::Value& s : all.arrayAt("stations")->items)
        if (s.stringAt("call") && *s.stringAt("call") == call) return s;
    return json::Value::object();
}

// Why an action couldn't be done, as the phone shows it.
std::string refusal(Phone& p, const std::string& action, const std::string& value)
{
    try
    {
        return p.client.action(action, value, now) ? "done" : "";
    }
    catch (const std::exception& e)
    {
        return e.what();
    }
}
} // namespace

int main()
{
    // Our roll call's Hands, for the phone's menu: those with a call.
    {
        broadcast::Message m;
        CHECK_EQ(client::handSnapshot(m), std::string("[]"));
        for (const char* call : {"K7QTH", "", "W1QSO"})
        {
            broadcast::Message::Hand h;
            h.call = call;
            h.hash = 0xa1b2c3;
            h.acceptsSessions = h.call == "K7QTH";
            m.hands.push_back(h);
        }
        CHECK_EQ(client::handSnapshot(m),
                 std::string("[{\"call\":\"K7QTH\",\"sessions\":true},{\"call\":\"W1QSO\",\"sessions\":false}]"));
    }

    const auto base = std::filesystem::temp_directory_path() /
        ("ragtime-client-chat-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    FakeAir air;
    FakeHost hostA(air), hostB(air);
    for (FakeHost* h : {&hostA, &hostB})
    {
        h->setIdleBroadcastMs(1);
        h->setReportsSnr(true);
    }
    {
        Phone a("TESTA", (base / "a").string(), hostA.kissPort(), hostA.commandPort());
        Phone b("TESTB", (base / "b").string(), hostB.kissPort(), hostB.commandPort());
        std::vector<Phone*> both = {&a, &b};
        CHECK(run(air, both, [&] { return a.has("ready", "true") && b.has("ready", "true"); }));

        // Our own square, and the palette in its menu order.
        const json::Value first = shown(a);
        CHECK(first.stringAt("home") && *first.stringAt("home") == "CN87");
        const auto* palette = first.arrayAt("palette");
        CHECK(palette != nullptr && palette->items.size() == protocol::reactionPalette().size());
        if (palette != nullptr && !palette->items.empty())
        {
            CHECK(palette->items.front().numberAt("code") == 1.0);
            CHECK(*palette->items.front().stringAt("shown") == "\xf0\x9f\x91\x8d");
            CHECK(*palette->items.front().stringAt("name") == "thumbs up");
            CHECK(!*palette->items.front().boolAt("word"));
            CHECK(*palette->items.back().boolAt("word"));
        }

        // A line to all: its state, and nothing on the far end's, as no
        // seal lists unsealed chat.
        CHECK(a.client.action("broadcast", "good evening all", now));
        CHECK(badge(a, "good evening") == "queued" || badge(a, "good evening") == "sending");
        CHECK(run(air, both, [&] { return badge(a, "good evening") == "sent" && badge(b, "good evening") == ""; }));
        // An @line, acknowledged.
        CHECK(a.client.action("broadcast", "@TESTB are you there", now));
        CHECK(run(air, both, [&] { return badge(a, "are you there") == "acknowledged"; }));

        // Ours goes again: the same line, listed once at the far end, and
        // acknowledged again. Not theirs, and not one still on its way.
        CHECK(line(a, "are you there").boolAt("canResend").value_or(false));
        CHECK(!line(b, "are you there").boolAt("canResend").has_value());
        const std::string again = "b:" + id(line(a, "are you there"));
        CHECK_EQ(refusal(b, "resend", "b:" + id(line(b, "are you there"))), std::string("That line can't go again now"));
        CHECK_EQ(refusal(a, "resend", again), std::string("done"));
        CHECK(!line(a, "are you there").boolAt("canResend").has_value());
        CHECK_EQ(refusal(a, "resend", again), std::string("That line can't go again now"));
        CHECK(run(air, both, [&] { return badge(a, "are you there") == "acknowledged"; }));
        {
            size_t times = 0;
            const json::Value all = shown(b);
            for (const json::Value& row : all.arrayAt("broadcast")->items)
                if (row.stringAt("text")->find("are you there") != std::string::npos) times++;
            CHECK_EQ(times, (size_t)1);
        }
        for (const char* bad : {"", "41", "b:", "x:41", "b:4x", "s:-1", "b:123456789012345678901"})
            CHECK_EQ(refusal(a, "resend", bad), std::string("resend takes one of our lines, as b:41 on D2G or s:7 in the ragchew"));

        // The station heard, with its square for the globe.
        CHECK(station(b, "TESTA").stringAt("locator") && *station(b, "TESTA").stringAt("locator") == "CN87");
        CHECK(station(b, "TESTA").stringAt("noPing") && station(b, "TESTA").stringAt("noPing")->empty());

        // Reactions: theirs takes one, ours doesn't.
        CHECK(*line(b, "good evening").boolAt("canReact"));
        CHECK(!*line(a, "good evening").boolAt("canReact"));
        CHECK(line(b, "good evening").arrayAt("reactions") == nullptr);
        const std::string there = id(line(b, "good evening"));
        CHECK_EQ(refusal(b, "react", there + " 1"), std::string("done"));
        {
            const json::Value row = line(b, "good evening");
            const auto* chips = row.arrayAt("reactions");
            CHECK(chips != nullptr && chips->items.size() == 1);
            CHECK(*chips->items.front().boolAt("mine") && *chips->items.front().boolAt("waiting"));
            CHECK(chips->items.front().numberAt("code") == 1.0);
        }
        // Changed its mind before it went, then gave it after all.
        CHECK_EQ(refusal(b, "react", there + " 0"), std::string("done"));
        CHECK(line(b, "good evening").arrayAt("reactions") == nullptr);
        CHECK_EQ(refusal(b, "react", there + " 0"), std::string("That reaction has gone already"));
        CHECK_EQ(refusal(b, "react", there + " 1"), std::string("done"));
        CHECK(run(air, both, [&] { return line(a, "good evening").arrayAt("reactions") != nullptr; }));
        {
            const json::Value row = line(a, "good evening");
            const json::Value& chip = row.arrayAt("reactions")->items.front();
            CHECK(*chip.stringAt("shown") == "\xf0\x9f\x91\x8d");
            CHECK(!*chip.boolAt("mine") && !*chip.boolAt("waiting"));
            CHECK(chip.arrayAt("calls")->items.size() == 1 && chip.arrayAt("calls")->items.front().string == "TESTB");
        }
        CHECK(run(air, both, [&] {
            const json::Value row = line(b, "good evening");
            const auto* chips = row.arrayAt("reactions");
            return chips != nullptr && !*chips->items.front().boolAt("waiting");
        }));
        CHECK_EQ(refusal(b, "react", there + " 0"), std::string("That reaction has gone already"));
        CHECK_EQ(refusal(a, "react", id(line(a, "good evening")) + " 1"), std::string("That line can't take this reaction"));
        CHECK_EQ(refusal(b, "react", "99999 1"), std::string("That line can't take this reaction"));
        for (const char* bad : {"", "1", "1 ", " 1", "x 1", "1 x", "1 999", "1 200", "-1 1", "1 1 1"})
        {
            CHECK(!client::reactAsk(bad));
            CHECK(refusal(b, "react", bad).find("react takes") == 0);
        }

        // A ping, answered by itself; while it goes out, no second one.
        CHECK_EQ(refusal(a, "ping", "testb"), std::string("done"));
        CHECK_EQ(*station(a, "TESTB").stringAt("noPing"), std::string("a ping to it is still going out"));
        CHECK_EQ(refusal(a, "ping", "TESTB"), std::string("No ping to TESTB: a ping to it is still going out"));
        CHECK(run(air, both, [&] { return line(a, "Pong from TESTB").numberAt("kind") == 3.0; }));
        CHECK_EQ(badge(a, "Pong from TESTB"), std::string("acknowledged"));
        CHECK(line(b, "TESTA pinged us").numberAt("kind") == 3.0);
        CHECK_EQ(badge(b, "TESTA pinged us"), std::string());
        CHECK(!*line(a, "Pong from TESTB").boolAt("canReact"));
        CHECK(refusal(a, "ping", "not a call").find("Enter a callsign") == 0);

        // A file on D2G is sealed, at both ends, on a station's first run
        // too, when it has no seal chain saved yet.
        const std::string news(2500, 'n');
        CHECK(a.client.action("file-broadcast", a.import("news.bin", news), now));
        CHECK(run(air, both, [&] { return b.row("news.bin", "b").flag("receive"); }));
        CHECK(b.client.action("file-receive", b.row("news.bin", "b").text("key"), now));
        CHECK(run(air, both, [&] { return badge(a, "news.bin") == "sealed" && badge(b, "news.bin") == "sealed"; }, 15000));

        // In a ragchew nothing goes on D2G, and its lines show Delivered.
        CHECK(a.client.action("call", "TESTB", now));
        CHECK(run(air, both, [&] { return a.has("phase", "2") && b.has("phase", "2"); }));
        CHECK_EQ(refusal(a, "ping", "TESTB"), std::string("No ping to TESTB: our session holds D2G"));
        CHECK(a.client.action("session", "hello there", now));
        CHECK(run(air, both, [&] {
            const json::Value all = shown(a);
            const auto* rows = all.arrayAt("session");
            return !rows->items.empty() && *rows->items.back().stringAt("badge") == "delivered";
        }));
        // There, Re-send is a new line of the same words; with nobody there, none.
        auto said = [&](const Phone& p) {
            size_t times = 0;
            const json::Value all = shown(p);
            for (const json::Value& row : all.arrayAt("session")->items)
                if (row.stringAt("text")->find("hello there") != std::string::npos) times++;
            return times;
        };
        std::string talk;
        {
            const json::Value all = shown(a);
            for (const json::Value& row : all.arrayAt("session")->items)
                if (*row.stringAt("text") == "hello there" && row.boolAt("canResend").value_or(false)) talk = "s:" + id(row);
        }
        CHECK(!talk.empty());
        CHECK_EQ(refusal(a, "resend", talk), std::string("done"));
        CHECK(run(air, both, [&] { return said(a) == 2 && said(b) == 2; }));
        CHECK(a.client.action("abort", "", now));
        CHECK(run(air, both, [&] { return a.has("active", "false") && b.has("active", "false"); }));
        CHECK_EQ(refusal(a, "resend", talk), std::string("That line can't go again now"));

        // Sessions off: nobody's call gets through and we make none, and the
        // next line's Hello tells the net. On again, all is as before.
        CHECK(a.has("sessions", "true") && b.has("sessions", "true"));
        CHECK_EQ(refusal(b, "sessions", "false"), std::string("done"));
        CHECK(b.has("sessions", "false"));
        CHECK(run(air, both, [&] { return !hostB.listening(); }));
        CHECK_EQ(refusal(b, "call", "TESTA"), std::string("Sessions are off in Settings"));
        CHECK(b.has("active", "false"));
        CHECK(a.client.action("call", "TESTB", now));
        CHECK(run(air, both, [&] { return a.has("active", "false"); }, 60000));
        CHECK(b.has("active", "false"));
        CHECK(run(air, both, [&] { return a.has("ready", "true") && station(b, "TESTA").stringAt("noPing")->empty(); }));
        CHECK(b.client.action("broadcast", "broadcast only tonight", now));
        CHECK(run(air, both, [&] { return badge(b, "broadcast only") == "sent"; }));
        CHECK(run(air, both, [&] { return station(a, "TESTB").stringAt("status")->find("No sessions") != std::string::npos; }));
        CHECK_EQ(refusal(b, "sessions", "true"), std::string("done"));
        CHECK(run(air, both, [&] { return hostB.listening(); }));
        CHECK(b.client.action("call", "TESTA", now));
        CHECK(run(air, both, [&] { return a.has("phase", "2") && b.has("phase", "2"); }));
        // Switched off in one: it goes on until it is left, and then none.
        CHECK_EQ(refusal(b, "sessions", "false"), std::string("done"));
        CHECK(b.client.action("session", "still here", now));
        CHECK(run(air, both, [&] {
            const json::Value all = shown(b);
            const auto* rows = all.arrayAt("session");
            return !rows->items.empty() && *rows->items.back().stringAt("badge") == "delivered";
        }));
        CHECK(b.has("phase", "2"));
        CHECK(b.client.action("abort", "", now));
        CHECK(run(air, both, [&] { return a.has("active", "false") && b.has("active", "false"); }));
        CHECK_EQ(refusal(b, "call", "TESTA"), std::string("Sessions are off in Settings"));
    }
    {
        // Off before the modem is there: it is told so from the start.
        Phone c("TESTB", (base / "c").string(), hostB.kissPort(), hostB.commandPort());
        CHECK(c.client.action("sessions", "false", now));
        CHECK(run(air, {&c}, [&] { return c.has("ready", "true"); }));
        CHECK(!hostB.listening());
        CHECK(c.has("sessions", "false"));
    }
    {
        // From the log, a line keeps its state's badge and no seal's.
        Phone a("TESTA", (base / "a").string(), hostA.kissPort(), hostA.commandPort());
        CHECK_EQ(badge(a, "good evening"), std::string("sent"));
        CHECK_EQ(badge(a, "are you there"), std::string("acknowledged"));
        // Not connected: no ping, and why.
        CHECK_EQ(refusal(a, "ping", "TESTB"), std::string("No ping to TESTB: not on D2G"));
    }
    std::filesystem::remove_all(base);
    return ragtime_test::finish();
}
