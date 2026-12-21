// Gpsd: the station's position from gpsd, the GPS daemon, for a locator
// that follows a station on the move (Settings > Station, "Poll gpsd").
//
// Ragtime asks now and then rather than staying connected: each time it
// connects, sends gpsd's WATCH command, reads its JSON lines until one
// holds a fix, and hangs up. GpsdAsk is one such ask, with no socket;
// app/src/GpsdClient carries its bytes. Ragtime never starts gpsd.
//
// The protocol is gpsd's own (its gpsd_json manual page): a VERSION line
// as it answers, DEVICES listing the receivers it has, then a TPV line
// about once a second, whose "mode" is 2 or 3 once there is a fix.
#ifndef RAGTIME_RADIO_GPSD_H
#define RAGTIME_RADIO_GPSD_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "ragtime/globus/Globe.h"

namespace ragtime::radio
{

constexpr const char* GPSD_HOST = "127.0.0.1";
constexpr int GPSD_PORT = 2947;         // gpsd's own default

constexpr int GPSD_MIN_MINUTES = 1;
constexpr int GPSD_MAX_MINUTES = 1440;
constexpr int GPSD_MINUTES = 5;
// An ask that failed is tried again this soon, or at the next poll if
// that comes first.
constexpr uint64_t GPSD_RETRY_MS = 60 * 1000;

struct GpsdAddress
{
    std::string host;
    int port = GPSD_PORT;

    // "127.0.0.1:2947", "[::1]:2947".
    std::string name() const;
    bool operator==(const GpsdAddress& o) const { return host == o.host && port == o.port; }
};

// The address as typed: a name or an IPv4 or IPv6 address, with ":port"
// after it when it isn't gpsd's own ("127.0.0.1", "shack:2948", "::1",
// "[::1]:2948"). Nothing typed is GPSD_HOST; nothing comes back for what
// can't be an address.
std::optional<GpsdAddress> gpsdAddress(const std::string& typed);

// The same from two boxes, as Settings has them: the address alone, and
// its port (nothing typed is GPSD_PORT).
std::optional<GpsdAddress> gpsdAddress(const std::string& host, const std::string& port);

// One ask: request() to send, bytes() with what comes, until fix().
class GpsdAsk
{
public:
    static std::string request();

    void bytes(const char* data, size_t size);
    const std::optional<globus::LatLon>& fix() const { return fix_; }
    // What to say when the wait is over with no fix: the receiver has no
    // position yet, gpsd has no receiver, or nothing like gpsd answered.
    std::string problem() const;

private:
    void line(const std::string& text);

    std::string buffer_;
    std::optional<globus::LatLon> fix_;
    bool gpsd_ = false;         // it answered as gpsd does
    bool noReceiver_ = false;
    bool noFix_ = false;
};

// The locator for a fix: its subsquare, except that a fix just over the
// edge of the one we have (a tenth of a subsquare, some 500 m) keeps it,
// so a station parked on an edge doesn't swap between two as the GPS
// wanders.
std::string locatorAt(const globus::LatLon& fix, const std::string& current);

// When to ask next, after an ask that worked or didn't.
uint64_t gpsdNextMs(bool worked, int minutes, uint64_t nowMs);

} // namespace ragtime::radio

#endif
