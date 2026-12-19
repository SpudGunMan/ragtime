#include "ragtime/spot/Mqtt.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ragtime
{
namespace spot
{

namespace
{

constexpr uint8_t CONNECT = 1;
constexpr uint8_t CONNACK = 2;
constexpr uint8_t PUBLISH = 3;
constexpr uint8_t PUBACK = 4;
constexpr uint8_t SUBSCRIBE = 8;
constexpr uint8_t SUBACK = 9;
constexpr uint8_t PINGREQ = 12;
constexpr uint8_t PINGRESP = 13;
constexpr uint8_t DISCONNECT = 14;

void put16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v >> 8));
    out.push_back(static_cast<uint8_t>(v));
}

void putString(std::vector<uint8_t>& out, const std::string& s)
{
    put16(out, static_cast<uint16_t>(s.size()));
    out.insert(out.end(), s.begin(), s.end());
}

std::vector<uint8_t> packet(uint8_t type, uint8_t flags, const std::vector<uint8_t>& body)
{
    std::vector<uint8_t> out;
    out.push_back(static_cast<uint8_t>(type << 4 | flags));
    putRemainingLength(out, body.size());
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

uint16_t get16(const std::vector<uint8_t>& b, size_t at)
{
    return static_cast<uint16_t>(b[at] << 8 | b[at + 1]);
}

const char* connackWhy(uint8_t code)
{
    switch (code)
    {
    case 1: return "the server refused MQTT 3.1.1";
    case 2: return "the server refused the client id";
    case 3: return "the server is unavailable";
    case 4: return "the server refused the user name or password";
    case 5: return "the server refused us";
    }
    return "the server refused the connection";
}

} // namespace

void putRemainingLength(std::vector<uint8_t>& out, size_t length)
{
    do
    {
        uint8_t byte = static_cast<uint8_t>(length % 128);
        length /= 128;
        if (length > 0) byte |= 0x80;
        out.push_back(byte);
    } while (length > 0);
}

std::vector<uint8_t> mqttConnect(const std::string& clientId, uint16_t keepAliveS)
{
    std::vector<uint8_t> body;
    putString(body, "MQTT");
    body.push_back(4);          // 3.1.1
    body.push_back(0x02);       // a clean session; no will, user or password
    put16(body, keepAliveS);
    putString(body, clientId);
    return packet(CONNECT, 0, body);
}

std::vector<uint8_t> mqttSubscribe(uint16_t packetId, const std::vector<std::string>& topics)
{
    std::vector<uint8_t> body;
    put16(body, packetId);
    for (const std::string& topic : topics)
    {
        putString(body, topic);
        body.push_back(0);      // QoS 0
    }
    return packet(SUBSCRIBE, 0x2, body);
}

std::vector<uint8_t> mqttPingRequest()
{
    return packet(PINGREQ, 0, {});
}

std::vector<uint8_t> mqttDisconnect()
{
    return packet(DISCONNECT, 0, {});
}

std::vector<uint8_t> mqttPubAck(uint16_t packetId)
{
    std::vector<uint8_t> body;
    put16(body, packetId);
    return packet(PUBACK, 0, body);
}

//-------------------------------------------------------------------------
// MqttReader
//-------------------------------------------------------------------------

void MqttReader::add(const uint8_t* data, size_t size)
{
    if (broken_) return;
    buffer_.insert(buffer_.end(), data, data + size);
}

bool MqttReader::next(MqttPacket& packet)
{
    if (broken_ || buffer_.size() < 2) return false;
    size_t length = 0;
    size_t multiplier = 1;
    size_t at = 1;
    for (;;)
    {
        if (at >= buffer_.size()) return false;     // the length isn't all here yet
        if (at > 4)
        {
            broken_ = true;
            return false;
        }
        uint8_t byte = buffer_[at++];
        length += (byte & 0x7f) * multiplier;
        multiplier *= 128;
        if ((byte & 0x80) == 0) break;
    }
    if (length > MAX_PACKET)
    {
        broken_ = true;
        return false;
    }
    if (buffer_.size() < at + length) return false;
    packet.type = static_cast<uint8_t>(buffer_[0] >> 4);
    packet.flags = static_cast<uint8_t>(buffer_[0] & 0x0f);
    packet.body.assign(buffer_.begin() + static_cast<std::ptrdiff_t>(at),
                       buffer_.begin() + static_cast<std::ptrdiff_t>(at + length));
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(at + length));
    return true;
}

void MqttReader::reset()
{
    buffer_.clear();
    broken_ = false;
}

//-------------------------------------------------------------------------
// MqttSession
//-------------------------------------------------------------------------

MqttSession::MqttSession(std::string clientId, std::vector<std::string> topics, uint16_t keepAliveS)
    : clientId_(std::move(clientId)), topics_(std::move(topics)), keepAliveS_(keepAliveS)
{
}

void MqttSession::send(const std::vector<uint8_t>& bytes, uint64_t nowMs)
{
    out_.insert(out_.end(), bytes.begin(), bytes.end());
    sentMs_ = nowMs;
}

void MqttSession::opened(uint64_t nowMs)
{
    reader_.reset();
    out_.clear();
    open_ = true;
    up_ = false;
    pingOut_ = false;
    heardMs_ = nowMs;
    send(mqttConnect(clientId_, keepAliveS_), nowMs);
}

void MqttSession::received(const uint8_t* data, size_t size, uint64_t nowMs)
{
    if (!open_) return;
    reader_.add(data, size);
    MqttPacket p;
    while (open_ && reader_.next(p))
    {
        heardMs_ = nowMs;
        handle(p, nowMs);
    }
    if (open_ && reader_.broken()) down("the feed sent something that isn't MQTT");
}

void MqttSession::handle(const MqttPacket& p, uint64_t nowMs)
{
    switch (p.type)
    {
    case CONNACK:
        if (p.body.size() < 2)
        {
            down("a short CONNACK");
            return;
        }
        if (p.body[1] != 0)
        {
            Event e;
            e.kind = Event::Kind::Refused;
            e.why = connackWhy(p.body[1]);
            events_.push_back(e);
            down(e.why);
            return;
        }
        up_ = true;
        events_.push_back(Event{Event::Kind::Up, "", "", ""});
        if (!topics_.empty())
        {
            uint16_t id = nextId_++;
            if (nextId_ == 0) nextId_ = 1;
            send(mqttSubscribe(id, topics_), nowMs);
        }
        return;
    case SUBACK:
    {
        bool all = p.body.size() >= 2 + topics_.size();
        for (size_t i = 2; all && i < p.body.size(); i++) all = p.body[i] != 0x80;
        if (all)
        {
            events_.push_back(Event{Event::Kind::Subscribed, "", "", ""});
        }
        else
        {
            Event e;
            e.kind = Event::Kind::Refused;
            e.why = "the feed refused a subscription";
            events_.push_back(e);
        }
        return;
    }
    case PUBLISH:
    {
        if (p.body.size() < 2)
        {
            down("a short PUBLISH");
            return;
        }
        size_t topicLength = get16(p.body, 0);
        size_t at = 2 + topicLength;
        uint8_t qos = static_cast<uint8_t>((p.flags >> 1) & 3);
        if (at > p.body.size() || (qos > 0 && at + 2 > p.body.size()))
        {
            down("a PUBLISH that doesn't add up");
            return;
        }
        Event e;
        e.kind = Event::Kind::Message;
        e.topic.assign(p.body.begin() + 2, p.body.begin() + static_cast<std::ptrdiff_t>(at));
        if (qos > 0)
        {
            // We ask for QoS 0; a server that sends more still gets its answer.
            if (qos == 1) send(mqttPubAck(get16(p.body, at)), nowMs);
            at += 2;
        }
        e.payload.assign(p.body.begin() + static_cast<std::ptrdiff_t>(at), p.body.end());
        events_.push_back(std::move(e));
        return;
    }
    case PINGRESP:
        pingOut_ = false;
        return;
    default:
        return;     // nothing else is ours to answer
    }
}

void MqttSession::tick(uint64_t nowMs)
{
    if (!open_) return;
    uint64_t keep = static_cast<uint64_t>(keepAliveS_) * 1000;
    if (keep == 0) return;
    if (nowMs >= heardMs_ + keep * 3 / 2)
    {
        down(up_ ? "the feed went quiet" : "the feed didn't answer");
        return;
    }
    // A ping at three quarters of the keep-alive keeps the server's
    // one-and-a-half from ever running out.
    if (up_ && !pingOut_ && nowMs >= sentMs_ + keep * 3 / 4)
    {
        pingOut_ = true;
        send(mqttPingRequest(), nowMs);
    }
}

void MqttSession::down(const std::string& why)
{
    if (!open_) return;
    open_ = false;
    up_ = false;
    Event e;
    e.kind = Event::Kind::Down;
    e.why = why;
    events_.push_back(e);
}

void MqttSession::closed()
{
    open_ = false;
    up_ = false;
    pingOut_ = false;
    reader_.reset();
}

void MqttSession::close()
{
    if (open_) out_ = mqttDisconnect();
    open_ = false;
    up_ = false;
}

std::vector<uint8_t> MqttSession::takeOutgoing()
{
    std::vector<uint8_t> out;
    out.swap(out_);
    return out;
}

std::vector<MqttSession::Event> MqttSession::takeEvents()
{
    std::vector<Event> out;
    out.swap(events_);
    return out;
}

} // namespace spot
} // namespace ragtime
