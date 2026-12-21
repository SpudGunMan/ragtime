#include "ragtime/radio/Gpsd.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "ragtime/Translate.h"
#include "ragtime/json/Json.h"

namespace ragtime::radio
{

namespace
{

// gpsd's longest line (a SKY report of every satellite) is about 10 KB.
constexpr size_t LONGEST_LINE = 64 * 1024;

// A subsquare is 5' of longitude by 2.5' of latitude.
constexpr double SUBSQUARE_LON = 1.0 / 12.0;
constexpr double SUBSQUARE_LAT = 1.0 / 24.0;
constexpr double EDGE = 0.1;

std::string trimmed(const std::string& text)
{
    const char* space = " \t\r\n";
    size_t from = text.find_first_not_of(space);
    if (from == std::string::npos) return std::string();
    return text.substr(from, text.find_last_not_of(space) - from + 1);
}

// 1 to 65535, or 0.
int portOf(const std::string& digits)
{
    if (digits.empty() || digits.size() > 5 || digits.find_first_not_of("0123456789") != std::string::npos) return 0;
    int port = std::atoi(digits.c_str());
    return port <= 65535 ? port : 0;
}

} // namespace

std::string GpsdAddress::name() const
{
    bool v6 = host.find(':') != std::string::npos;
    return (v6 ? "[" + host + "]" : host) + ":" + std::to_string(port);
}

std::optional<GpsdAddress> gpsdAddress(const std::string& typed)
{
    std::string text = trimmed(typed);
    GpsdAddress a;
    a.host = GPSD_HOST;
    if (text.empty()) return a;
    if (text.find_first_of(" \t\r\n/") != std::string::npos) return std::nullopt;

    std::string port;
    bool hasPort = false;
    if (text.front() == '[')
    {
        size_t end = text.find(']');
        if (end == std::string::npos) return std::nullopt;
        a.host = text.substr(1, end - 1);
        // Only an IPv6 address goes in brackets.
        if (a.host.find(':') == std::string::npos) return std::nullopt;
        std::string rest = text.substr(end + 1);
        if (!rest.empty() && rest.front() != ':') return std::nullopt;
        hasPort = !rest.empty();
        if (hasPort) port = rest.substr(1);
    }
    else if (std::count(text.begin(), text.end(), ':') == 1)
    {
        size_t colon = text.find(':');
        a.host = text.substr(0, colon);
        port = text.substr(colon + 1);
        hasPort = true;
    }
    else
    {
        a.host = text;  // a name, IPv4, or a bare IPv6 address
    }
    if (a.host.empty() || a.host.find_first_of("[]") != std::string::npos) return std::nullopt;
    if (hasPort)
    {
        a.port = portOf(port);
        if (a.port == 0) return std::nullopt;
    }
    return a;
}

std::optional<GpsdAddress> gpsdAddress(const std::string& host, const std::string& port)
{
    std::optional<GpsdAddress> a = gpsdAddress(host);
    if (!a) return std::nullopt;
    // A port after the address too: which of the two is meant?
    std::string alone = trimmed(host);
    if (!alone.empty() && alone != a->host && alone != "[" + a->host + "]") return std::nullopt;
    std::string digits = trimmed(port);
    a->port = digits.empty() ? GPSD_PORT : portOf(digits);
    if (a->port == 0) return std::nullopt;
    return a;
}

std::string GpsdAsk::request()
{
    return "?WATCH={\"enable\":true,\"json\":true};\n";
}

void GpsdAsk::bytes(const char* data, size_t size)
{
    buffer_.append(data, size);
    size_t from = 0;
    for (size_t end; !fix_ && (end = buffer_.find('\n', from)) != std::string::npos; from = end + 1)
        line(buffer_.substr(from, end - from));
    buffer_.erase(0, from);
    if (buffer_.size() > LONGEST_LINE) buffer_.clear();
}

void GpsdAsk::line(const std::string& text)
{
    json::Value v;
    if (!json::parse(trimmed(text), v, nullptr) || !v.isObject()) return;
    const std::string* kind = v.stringAt("class");
    if (kind == nullptr) return;
    if (*kind == "VERSION")
    {
        gpsd_ = true;
    }
    else if (*kind == "DEVICES")
    {
        gpsd_ = true;
        const json::Value* devices = v.arrayAt("devices");
        noReceiver_ = devices != nullptr && devices->items.empty();
    }
    else if (*kind == "TPV")
    {
        gpsd_ = true;
        noReceiver_ = false;
        std::optional<double> lat = v.numberAt("lat");
        std::optional<double> lon = v.numberAt("lon");
        if (v.numberAt("mode").value_or(0.0) < 2.0 || !lat || !lon || !(std::fabs(*lat) <= 90.0)
            || !(std::fabs(*lon) <= 180.0))
        {
            noFix_ = true;
            return;
        }
        fix_ = globus::LatLon{*lat, *lon};
    }
}

std::string GpsdAsk::problem() const
{
    if (noReceiver_) return tr("gpsd has no GPS receiver");
    if (noFix_) return tr("the GPS receiver has no position yet");
    if (gpsd_) return tr("gpsd gave no position");
    return tr("no answer from gpsd");
}

std::string locatorAt(const globus::LatLon& fix, const std::string& current)
{
    std::string kept = globus::tidyLocator(current);
    globus::LatLon centre;
    if (kept.size() == 6 && globus::locatorCentre(kept, centre))
    {
        // The short way round, past 180 degrees too.
        double east = std::fabs(std::remainder(fix.lon - centre.lon, 360.0));
        double north = std::fabs(fix.lat - centre.lat);
        if (east <= SUBSQUARE_LON * (0.5 + EDGE) && north <= SUBSQUARE_LAT * (0.5 + EDGE)) return kept;
    }
    return globus::locatorOf(fix);
}

uint64_t gpsdNextMs(bool worked, int minutes, uint64_t nowMs)
{
    uint64_t every = static_cast<uint64_t>(std::clamp(minutes, GPSD_MIN_MINUTES, GPSD_MAX_MINUTES)) * 60 * 1000;
    return nowMs + (worked ? every : std::min(every, GPSD_RETRY_MS));
}

} // namespace ragtime::radio
