#include "FakePskReporter.h"

#include "ragtime/radio/Bands.h"
#include "ragtime/spot/Feed.h"
#include "ragtime/spot/Ipfix.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace ragtime;

namespace
{

constexpr uint64_t FIRST_HEARD_MS = 20000;
constexpr uint64_t HEARD_EVERY_MS = 90000;

std::vector<std::string> split(const std::string& s, char by)
{
    std::vector<std::string> out(1);
    for (char c : s)
    {
        if (c == by) out.emplace_back();
        else out.back() += c;
    }
    return out;
}

std::string band(uint64_t hz)
{
    // The feed's names: "20m", not the path log's "20 m".
    std::string b = radio::bandOf(hz);
    b.erase(std::remove(b.begin(), b.end(), ' '), b.end());
    return b.empty() ? "UNKNOWN" : b;
}

std::string spotJson(uint64_t sq, uint64_t hz, int snr, uint64_t t, const std::string& sender,
                     const std::string& senderLocator, const std::string& receiver, const std::string& receiverLocator)
{
    char text[512];
    std::snprintf(text, sizeof text,
                  "{\"sq\":%llu,\"f\":%llu,\"md\":\"DATA2G\",\"rp\":%d,\"t\":%llu,\"sc\":\"%s\",\"sl\":\"%s\","
                  "\"rc\":\"%s\",\"rl\":\"%s\",\"sa\":0,\"ra\":0,\"b\":\"%s\"}",
                  (unsigned long long)sq, (unsigned long long)hz, snr, (unsigned long long)t, sender.c_str(),
                  senderLocator.c_str(), receiver.c_str(), receiverLocator.c_str(), band(hz).c_str());
    return text;
}

std::string topic(uint64_t hz, const std::string& sender, const std::string& receiver,
                  const std::string& senderLocator, const std::string& receiverLocator)
{
    auto grid = [](const std::string& l) { return l.size() >= 4 ? l.substr(0, 4) : std::string("UNKNOWN"); };
    return "pskr/filter/v2raw/" + band(hz) + "/DATA2G/" + spot::topicCall(sender) + "/" + spot::topicCall(receiver)
           + "/" + grid(senderLocator) + "/" + grid(receiverLocator) + "/0/0";
}

} // namespace

FakePskReporter::FakePskReporter(int port, std::vector<Station> stations) : stations_(std::move(stations))
{
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)port);
    udp_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    if (listener_ >= 0) ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    if (udp_ < 0 || listener_ < 0 || ::bind(udp_, (sockaddr*)&addr, sizeof(addr)) != 0
        || ::bind(listener_, (sockaddr*)&addr, sizeof(addr)) != 0 || ::listen(listener_, 4) != 0)
    {
        if (udp_ >= 0) ::close(udp_);
        if (listener_ >= 0) ::close(listener_);
        throw std::runtime_error("can't listen on " + std::to_string(port) + " for --pskr");
    }
    ::fcntl(udp_, F_SETFL, O_NONBLOCK);
    ::fcntl(listener_, F_SETFL, O_NONBLOCK);
}

FakePskReporter::~FakePskReporter()
{
    for (const Client& c : clients_) ::close(c.fd);
    ::close(udp_);
    ::close(listener_);
}

bool FakePskReporter::matches(const std::string& filter, const std::string& topic)
{
    std::vector<std::string> f = split(filter, '/');
    std::vector<std::string> t = split(topic, '/');
    for (size_t i = 0; i < f.size(); i++)
    {
        if (f[i] == "#") return true;
        if (i >= t.size()) return false;
        if (f[i] != "+" && f[i] != t[i]) return false;
    }
    return f.size() == t.size();
}

void FakePskReporter::write(int fd, const std::vector<uint8_t>& bytes)
{
    size_t at = 0;
    while (at < bytes.size())
    {
        ssize_t n = ::send(fd, bytes.data() + at, bytes.size() - at, MSG_NOSIGNAL);
        if (n > 0) at += (size_t)n;
        else if (errno != EINTR && errno != EAGAIN) return;
    }
}

void FakePskReporter::publish(const std::string& topicName, const std::string& json)
{
    std::vector<uint8_t> body;
    body.push_back((uint8_t)(topicName.size() >> 8));
    body.push_back((uint8_t)topicName.size());
    body.insert(body.end(), topicName.begin(), topicName.end());
    body.insert(body.end(), json.begin(), json.end());
    std::vector<uint8_t> packet{0x30};
    spot::putRemainingLength(packet, body.size());
    packet.insert(packet.end(), body.begin(), body.end());
    for (Client& c : clients_)
    {
        if (c.closed) continue;
        for (const std::string& f : c.filters)
        {
            if (!matches(f, topicName)) continue;
            write(c.fd, packet);
            break;
        }
    }
}

void FakePskReporter::takeDatagrams(uint64_t nowMs)
{
    for (;;)
    {
        uint8_t buffer[2048];
        ssize_t n = ::recv(udp_, buffer, sizeof buffer, 0);
        if (n <= 0) return;
        datagrams_++;
        spot::Decoded d;
        std::string why;
        if (!spot::decodeDatagram(std::vector<uint8_t>(buffer, buffer + n), d, &why))
        {
            std::printf("fake PSKReporter: a datagram of %zd bytes that doesn't read: %s\n", n, why.c_str());
            std::fflush(stdout);
            continue;
        }
        reports_ += d.reports.size();
        std::printf("fake PSKReporter: %s %s (%s%s%s), sequence %u%s: %zu station(s)\n", d.receiver.callsign.c_str(),
                    d.receiver.locator.c_str(), d.receiver.software.c_str(), d.receiver.antenna.empty() ? "" : ", ",
                    d.receiver.antenna.c_str(), d.sequence, d.templates ? ", with templates" : "", d.reports.size());
        for (size_t i = 0; i < d.reports.size(); i++)
        {
            const spot::Report& r = d.reports[i];
            std::printf("  %-10s %10.6f MHz %+4d dB %s %-6s source %u\n", r.callsign.c_str(), r.frequencyHz / 1e6,
                        r.snrDb, r.mode.c_str(), r.locator.c_str(), i < d.sources.size() ? d.sources[i] : 0u);
            // To whoever follows this receiver's reports, as the feed would.
            publish(topic(r.frequencyHz, r.callsign, d.receiver.callsign, r.locator, d.receiver.locator),
                    spotJson(sequence_++, r.frequencyHz, r.snrDb, r.atSeconds, r.callsign, r.locator,
                             d.receiver.callsign, d.receiver.locator));
        }
        std::fflush(stdout);
    }
    (void)nowMs;
}

void FakePskReporter::serve(Client& c, uint64_t nowMs)
{
    uint8_t buffer[4096];
    for (;;)
    {
        ssize_t n = ::recv(c.fd, buffer, sizeof buffer, MSG_DONTWAIT);
        if (n > 0)
        {
            c.reader.add(buffer, (size_t)n);
            continue;
        }
        if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) c.closed = true;
        break;
    }
    spot::MqttPacket p;
    while (!c.closed && c.reader.next(p))
    {
        switch (p.type)
        {
            case 1:     // CONNECT
                write(c.fd, {0x20, 0x02, 0x00, 0x00});
                break;
            case 8:     // SUBSCRIBE
            {
                std::vector<uint8_t> granted;
                for (size_t at = 2; at + 2 <= p.body.size();)
                {
                    size_t len = (size_t)(p.body[at] << 8 | p.body[at + 1]);
                    if (at + 2 + len + 1 > p.body.size()) break;
                    std::string f(p.body.begin() + (long)at + 2, p.body.begin() + (long)(at + 2 + len));
                    c.filters.push_back(f);
                    granted.push_back(0);
                    std::vector<std::string> parts = split(f, '/');
                    if (parts.size() == 7 && parts[3] == "+" && parts[4] == "+" && parts[6] == "#")
                    {
                        c.heardCall = parts[5];
                        c.nextHeardMs = nowMs + FIRST_HEARD_MS;
                    }
                    std::printf("fake PSKReporter feed: subscribed to %s\n", f.c_str());
                    at += 2 + len + 1;
                }
                std::vector<uint8_t> ack{0x90};
                spot::putRemainingLength(ack, 2 + granted.size());
                ack.push_back(p.body.size() > 0 ? p.body[0] : 0);
                ack.push_back(p.body.size() > 1 ? p.body[1] : 0);
                ack.insert(ack.end(), granted.begin(), granted.end());
                write(c.fd, ack);
                std::fflush(stdout);
                break;
            }
            case 12:    // PINGREQ
                write(c.fd, {0xd0, 0x00});
                break;
            case 14:    // DISCONNECT
                c.closed = true;
                break;
            default:
                break;
        }
    }
    if (c.reader.broken()) c.closed = true;

    // A bot hears the subscriber now and then.
    if (!c.closed && !c.heardCall.empty() && !stations_.empty() && nowMs >= c.nextHeardMs)
    {
        c.nextHeardMs = nowMs + HEARD_EVERY_MS;
        const Station& s = stations_[nextStation_++ % stations_.size()];
        std::string call = c.heardCall;
        std::replace(call.begin(), call.end(), '.', '/');
        uint64_t hz = 14106500;
        int snr = -20 + (int)(sequence_ * 7 % 25);
        std::printf("fake PSKReporter feed: %s hears %s at %+d dB\n", s.call.c_str(), call.c_str(), snr);
        std::fflush(stdout);
        publish(topic(hz, call, s.call, "", s.locator),
                spotJson(sequence_++, hz, snr, nowMs / 1000, call, "", s.call, s.locator));
    }
}

void FakePskReporter::pump(uint64_t nowMs)
{
    for (int fd; (fd = ::accept(listener_, nullptr, nullptr)) >= 0;)
    {
        Client c;
        c.fd = fd;
        clients_.push_back(std::move(c));
    }
    takeDatagrams(nowMs);
    for (Client& c : clients_) serve(c, nowMs);
    for (auto c = clients_.begin(); c != clients_.end();)
    {
        if (c->closed)
        {
            ::close(c->fd);
            c = clients_.erase(c);
        }
        else
            ++c;
    }
}
