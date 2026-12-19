// The bench's PSKReporter on loopback: a Spotter's datagram reaches it by
// UDP and comes back on the MQTT feed to a subscriber, as Ragtime would see
// a report of its own land; and a bot hears the subscriber.
#include "Check.h"
#include "FakePskReporter.h"

#include "ragtime/spot/Feed.h"
#include "ragtime/spot/Mqtt.h"
#include "ragtime/spot/Spotter.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ragtime;

namespace
{

sockaddr_in loopback(int port)
{
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)port);
    return addr;
}

// Runs the session's bytes both ways until `done` or the steps run out;
// the fake's clock is `nowMs`.
template <typename Done>
bool converse(FakePskReporter& pskr, int fd, spot::MqttSession& session, std::vector<spot::MqttSession::Event>& events,
              uint64_t nowMs, Done done)
{
    for (int step = 0; step < 400; step++)
    {
        std::vector<uint8_t> out = session.takeOutgoing();
        if (!out.empty()) ::send(fd, out.data(), out.size(), MSG_NOSIGNAL);
        pskr.pump(nowMs);
        uint8_t buffer[4096];
        ssize_t n = ::recv(fd, buffer, sizeof buffer, MSG_DONTWAIT);
        if (n > 0) session.received(buffer, (size_t)n, nowMs);
        for (const spot::MqttSession::Event& e : session.takeEvents()) events.push_back(e);
        if (done()) return true;
        ::usleep(5000);
    }
    return false;
}

bool has(const std::vector<spot::MqttSession::Event>& events, spot::MqttSession::Event::Kind kind)
{
    for (const auto& e : events)
        if (e.kind == kind) return true;
    return false;
}

std::vector<spot::FeedSpot> spots(const std::vector<spot::MqttSession::Event>& events)
{
    std::vector<spot::FeedSpot> out;
    for (const auto& e : events)
    {
        spot::FeedSpot s;
        if (e.kind == spot::MqttSession::Event::Kind::Message && spot::parseFeedSpot(e.payload, s)) out.push_back(s);
    }
    return out;
}

} // namespace

int main()
{
    // Topic filters.
    CHECK(FakePskReporter::matches("pskr/filter/v2raw/+/+/K1ABC/#", "pskr/filter/v2raw/20m/DATA2G/K1ABC/W1AW/FN42/FN31/0/0"));
    CHECK(!FakePskReporter::matches("pskr/filter/v2raw/+/+/K1ABC/#", "pskr/filter/v2raw/20m/DATA2G/W1AW/K1ABC/FN31/FN42/0/0"));
    CHECK(FakePskReporter::matches("pskr/filter/v2raw/+/DATA2G/+/K1ABC/#",
                                   "pskr/filter/v2raw/20m/DATA2G/W1AW/K1ABC/FN31/FN42/0/0"));
    CHECK(!FakePskReporter::matches("pskr/filter/v2raw/+/FT8/+/K1ABC/#",
                                    "pskr/filter/v2raw/20m/DATA2G/W1AW/K1ABC/FN31/FN42/0/0"));
    CHECK(FakePskReporter::matches("a/+/c", "a/b/c"));
    CHECK(!FakePskReporter::matches("a/+/c", "a/b/c/d"));
    CHECK(FakePskReporter::matches("#", "a/b"));

    // A port of our own: try a few.
    std::unique_ptr<FakePskReporter> pskr;
    int port = 0;
    for (int p = 34739; p < 34799 && !pskr; p++)
    {
        try
        {
            pskr = std::make_unique<FakePskReporter>(p, std::vector<FakePskReporter::Station>{{"G4XYZ", "IO91wm"}});
            port = p;
        }
        catch (const std::exception&)
        {
        }
    }
    CHECK(pskr != nullptr);
    if (!pskr) return ragtime_test::finish();

    // The feed: connect and subscribe as SpotConnection does.
    int tcp = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr = loopback(port);
    CHECK_EQ(::connect(tcp, (sockaddr*)&addr, sizeof addr), 0);
    spot::MqttSession session(spot::feedClientId("K1ABC", 7), {spot::heardUsTopic("K1ABC"), spot::ourReportsTopic("K1ABC")});
    std::vector<spot::MqttSession::Event> events;
    uint64_t now = 1000;
    session.opened(now);
    CHECK(converse(*pskr, tcp, session, events, now,
                   [&] { return has(events, spot::MqttSession::Event::Kind::Subscribed); }));
    CHECK(has(events, spot::MqttSession::Event::Kind::Up));
    CHECK(session.up());
    events.clear();

    // A report of W1AW, sent by UDP as SpotConnection sends it.
    spot::Spotter spotter(42, 0);
    spotter.setReceiver({"K1ABC", "FN42ab", "Ragtime test", ""});
    spotter.dial(14105000, 0);
    spot::Heard heard;
    heard.atMs = 10000;
    heard.call = "W1AW";
    heard.snrDb = -7.0;
    heard.dialHz = 14105000;
    heard.sideband = spot::Sideband::Usb;
    heard.locator = "FN31pr";
    CHECK(spotter.heard(heard) == spot::Verdict::Queued);
    std::vector<std::vector<uint8_t>> datagrams = spotter.flush(20000);
    CHECK_EQ(datagrams.size(), (size_t)1);
    int udp = ::socket(AF_INET, SOCK_DGRAM, 0);
    for (const auto& d : datagrams) ::sendto(udp, d.data(), d.size(), 0, (sockaddr*)&addr, sizeof addr);
    CHECK(converse(*pskr, tcp, session, events, now, [&] { return !spots(events).empty(); }));
    CHECK_EQ(pskr->datagrams(), (size_t)1);
    CHECK_EQ(pskr->reports(), (size_t)1);
    std::vector<spot::FeedSpot> landed = spots(events);
    CHECK_EQ(landed.size(), (size_t)1);
    if (!landed.empty())
    {
        CHECK_EQ(landed[0].sender, std::string("W1AW"));
        CHECK_EQ(landed[0].receiver, std::string("K1ABC"));
        CHECK_EQ(landed[0].mode, std::string("DATA2G"));
        CHECK_EQ(landed[0].frequencyHz, (uint64_t)14106500);
        CHECK_EQ(landed[0].band, std::string("20m"));
        CHECK(landed[0].snrDb && *landed[0].snrDb == -7);
        // Our own report landing is not a station hearing us.
        CHECK(!spot::heardByEntry(landed[0], "K1ABC"));
    }
    events.clear();

    // A bot hears us 20 s after the subscription.
    now += 21000;
    CHECK(converse(*pskr, tcp, session, events, now, [&] { return !spots(events).empty(); }));
    std::vector<spot::FeedSpot> heardUs = spots(events);
    CHECK_EQ(heardUs.size(), (size_t)1);
    if (!heardUs.empty())
    {
        CHECK_EQ(heardUs[0].sender, std::string("K1ABC"));
        CHECK_EQ(heardUs[0].receiver, std::string("G4XYZ"));
        std::optional<radio::PathEntry> e = spot::heardByEntry(heardUs[0], "K1ABC");
        CHECK(e.has_value());
        if (e)
        {
            CHECK(e->heardBy);
            CHECK_EQ(e->call, std::string("G4XYZ"));
            CHECK_EQ(e->dialHz, (uint64_t)14105000);
        }
    }

    // Goodbye: the broker drops the client.
    session.close();
    std::vector<uint8_t> bye = session.takeOutgoing();
    ::send(tcp, bye.data(), bye.size(), MSG_NOSIGNAL);
    for (int i = 0; i < 20; i++)
    {
        pskr->pump(now);
        ::usleep(2000);
    }
    ::close(udp);
    ::close(tcp);
    return ragtime_test::finish();
}
