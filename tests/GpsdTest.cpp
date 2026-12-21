// The position from gpsd: the address as typed, gpsd's JSON lines in
// whatever pieces they come, what is said when no fix does, the locator
// that holds still on an edge, and when to ask again.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "Check.h"
#include "ragtime/globus/Globe.h"
#include "ragtime/radio/Gpsd.h"

using namespace ragtime;
using namespace ragtime::radio;

namespace
{

const std::string VERSION = "{\"class\":\"VERSION\",\"release\":\"3.25\",\"rev\":\"3.25\",\"proto_major\":3,\"proto_minor\":15}\r\n";
const std::string DEVICES = "{\"class\":\"DEVICES\",\"devices\":[{\"class\":\"DEVICE\",\"path\":\"/dev/ttyACM0\","
                            "\"driver\":\"u-blox\",\"activated\":\"2026-12-21T23:00:00.000Z\"}]}\r\n";
const std::string WATCH = "{\"class\":\"WATCH\",\"enable\":true,\"json\":true}\r\n";
const std::string NO_FIX = "{\"class\":\"TPV\",\"device\":\"/dev/ttyACM0\",\"mode\":1}\r\n";
const std::string FIX = "{\"class\":\"TPV\",\"device\":\"/dev/ttyACM0\",\"mode\":3,\"time\":\"2026-12-21T23:00:01.000Z\","
                        "\"lat\":45.523100000,\"lon\":-122.676500000,\"altHAE\":12.3,\"speed\":0.1}\r\n";

std::string named(const std::string& typed)
{
    std::optional<GpsdAddress> a = gpsdAddress(typed);
    return a ? a->name() : std::string("bad");
}

void addresses()
{
    CHECK_EQ(named(""), std::string("127.0.0.1:2947"));
    CHECK_EQ(named(" 127.0.0.1 "), std::string("127.0.0.1:2947"));
    CHECK_EQ(named("127.0.0.1:2948"), std::string("127.0.0.1:2948"));
    CHECK_EQ(named("localhost"), std::string("localhost:2947"));
    CHECK_EQ(named("shack.local:65535"), std::string("shack.local:65535"));
    CHECK_EQ(named("::1"), std::string("[::1]:2947"));
    CHECK_EQ(named("[::1]"), std::string("[::1]:2947"));
    CHECK_EQ(named("[fe80::2]:2948"), std::string("[fe80::2]:2948"));
    for (const char* bad : {":2947", "shack:", "shack:0", "shack:65536", "shack:29x", "shack:-1", "two words",
                            "[::1", "[::1]2947", "[shack]:2947", "[]", "gpsd://shack"})
        CHECK_EQ(named(bad), std::string("bad"));
}

void twoBoxes()
{
    auto both = [](const std::string& host, const std::string& port) {
        std::optional<GpsdAddress> a = gpsdAddress(host, port);
        return a ? a->name() : std::string("bad");
    };
    CHECK_EQ(both("", ""), std::string("127.0.0.1:2947"));
    CHECK_EQ(both(" shack ", " 2948 "), std::string("shack:2948"));
    CHECK_EQ(both("::1", "2947"), std::string("[::1]:2947"));
    CHECK_EQ(both("[::1]", "2948"), std::string("[::1]:2948"));
    // The port belongs in its own box.
    CHECK_EQ(both("shack:2948", "2947"), std::string("bad"));
    CHECK_EQ(both("[::1]:2947", ""), std::string("bad"));
    for (const char* bad : {"0", "65536", "29x", "-1"}) CHECK_EQ(both("shack", bad), std::string("bad"));
    // What Settings saves reads back the same.
    for (const char* host : {"shack", "127.0.0.1", "::1"})
        CHECK(gpsdAddress(gpsdAddress(host, "2948")->name()) == gpsdAddress(host, "2948"));
}

void reads()
{
    GpsdAsk ask;
    std::string all = VERSION + DEVICES + WATCH + NO_FIX + FIX;
    // A byte at a time, and no fix until its line is whole.
    for (size_t i = 0; i < all.size(); i++)
    {
        CHECK(!ask.fix());
        ask.bytes(&all[i], 1);
    }
    CHECK(ask.fix().has_value());
    if (ask.fix())
    {
        CHECK(std::fabs(ask.fix()->lat - 45.5231) < 1e-9);
        CHECK(std::fabs(ask.fix()->lon + 122.6765) < 1e-9);
        CHECK_EQ(globus::locatorOf(*ask.fix()), std::string("CN85pm"));
    }

    // All at once, the first fix is the answer; a 2D fix will do.
    GpsdAsk once;
    std::string two = "{\"mode\" : 2, \"class\" : \"TPV\", \"lon\" : 151.2, \"lat\" : -33.9}\n" + FIX;
    once.bytes(two.data(), two.size());
    CHECK(once.fix() && once.fix()->lat < 0.0);

    CHECK_EQ(GpsdAsk::request(), std::string("?WATCH={\"enable\":true,\"json\":true};\n"));
}

std::string problemAfter(const std::string& said)
{
    GpsdAsk ask;
    ask.bytes(said.data(), said.size());
    CHECK(!ask.fix());
    return ask.problem();
}

void problems()
{
    CHECK_EQ(problemAfter(""), std::string("no answer from gpsd"));
    CHECK_EQ(problemAfter("SSH-2.0-OpenSSH_9.6\r\n"), std::string("no answer from gpsd"));
    CHECK_EQ(problemAfter(VERSION + DEVICES + WATCH), std::string("gpsd gave no position"));
    CHECK_EQ(problemAfter(VERSION + "{\"class\":\"DEVICES\",\"devices\":[]}\r\n"), std::string("gpsd has no GPS receiver"));
    CHECK_EQ(problemAfter(VERSION + DEVICES + NO_FIX), std::string("the GPS receiver has no position yet"));
    // A mode that claims a fix with no position in it, or one off the earth.
    CHECK_EQ(problemAfter("{\"class\":\"TPV\",\"mode\":3}\n"), std::string("the GPS receiver has no position yet"));
    CHECK_EQ(problemAfter("{\"class\":\"TPV\",\"mode\":3,\"lat\":91,\"lon\":0}\n"),
             std::string("the GPS receiver has no position yet"));
    // An endless line isn't kept, and what follows it is still read.
    GpsdAsk ask;
    std::string junk(200 * 1024, 'x');
    ask.bytes(junk.data(), junk.size());
    std::string after = "\n" + FIX;
    ask.bytes(after.data(), after.size());
    CHECK(ask.fix().has_value());
}

void holdsStill()
{
    globus::LatLon c;
    CHECK(globus::locatorCentre("CN85pm", c));
    const double lonEdge = 1.0 / 24.0;
    const double latEdge = 1.0 / 48.0;
    globus::LatLon justEast{c.lat, c.lon + lonEdge * 1.05};
    CHECK_EQ(globus::locatorOf(justEast), std::string("CN85qm"));
    CHECK_EQ(locatorAt(justEast, "CN85pm"), std::string("CN85pm"));
    CHECK_EQ(locatorAt(justEast, "cn85PM"), std::string("CN85pm"));
    // And back again: the one we have, whichever it is.
    CHECK_EQ(locatorAt({c.lat, c.lon + lonEdge * 0.95}, "CN85qm"), std::string("CN85qm"));
    CHECK_EQ(locatorAt({c.lat + latEdge * 1.05, c.lon}, "CN85pm"), std::string("CN85pm"));
    // Well over the edge it moves.
    CHECK_EQ(locatorAt({c.lat, c.lon + lonEdge * 1.5}, "CN85pm"), std::string("CN85qm"));
    CHECK_EQ(locatorAt({c.lat + latEdge * 1.5, c.lon}, "CN85pm"), std::string("CN85pn"));
    // No locator yet, only a square, or nonsense: the fix's own.
    for (const char* had : {"", "CN85", "nowhere"}) CHECK_EQ(locatorAt(justEast, had), std::string("CN85qm"));
    // Across 180 degrees.
    CHECK_EQ(locatorAt({0.01, -179.999}, "RJ90xa"), std::string("RJ90xa"));
    CHECK_EQ(locatorAt({0.01, -179.95}, "RJ90xa"), std::string("AJ00aa"));
}

void whenNext()
{
    const uint64_t now = 1000000;
    CHECK_EQ(gpsdNextMs(true, 5, now), now + 5 * 60 * 1000);
    CHECK_EQ(gpsdNextMs(false, 5, now), now + GPSD_RETRY_MS);
    CHECK_EQ(gpsdNextMs(false, 1, now), now + 60 * 1000);
    // A settings file edited by hand.
    CHECK_EQ(gpsdNextMs(true, 0, now), now + 60 * 1000);
    CHECK_EQ(gpsdNextMs(true, 1000000, now), now + 1440ull * 60 * 1000);
}

} // namespace

int main()
{
    addresses();
    twoBoxes();
    reads();
    problems();
    holdsStill();
    whenNext();
    return ragtime_test::finish();
}
