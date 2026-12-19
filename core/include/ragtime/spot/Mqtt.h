// Just enough MQTT 3.1.1 to read PSKReporter's spots from the feed at
// mqtt.pskreporter.info (Tom Fanning M0LTE's, read-only): connect,
// subscribe at QoS 0, take what is published, keep the link alive.
// Nothing is ever published: the feed takes nothing, and our spots go to
// PSKReporter as IPFIX datagrams (Ipfix.h).
//
// No sockets and no clock, like HostLink: the app's socket hands bytes in
// and sends what takeOutgoing() gives, and the time is passed in.
#ifndef RAGTIME_SPOT_MQTT_H
#define RAGTIME_SPOT_MQTT_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ragtime
{
namespace spot
{

// The packets we send, whole.
std::vector<uint8_t> mqttConnect(const std::string& clientId, uint16_t keepAliveS);
std::vector<uint8_t> mqttSubscribe(uint16_t packetId, const std::vector<std::string>& topics);
std::vector<uint8_t> mqttPingRequest();
std::vector<uint8_t> mqttDisconnect();
std::vector<uint8_t> mqttPubAck(uint16_t packetId);

// MQTT's remaining length: 7 bits a byte, low first, at most 4 bytes.
void putRemainingLength(std::vector<uint8_t>& out, size_t length);

// One packet read off the stream.
struct MqttPacket
{
    uint8_t type = 0;           // the fixed header's high nibble: 2 CONNACK, 3 PUBLISH, 9 SUBACK, 13 PINGRESP
    uint8_t flags = 0;          // its low nibble
    std::vector<uint8_t> body;  // the rest, after the remaining length
};

// Cuts the byte stream into packets, however TCP splits it.
class MqttReader
{
public:
    // Anything bigger is a broken stream (a spot is a few hundred bytes).
    static constexpr size_t MAX_PACKET = 64 * 1024;

    void add(const uint8_t* data, size_t size);
    // The next whole packet, if there is one. False with broken() when
    // the stream can't be read any further.
    bool next(MqttPacket& packet);
    bool broken() const { return broken_; }
    void reset();

private:
    std::vector<uint8_t> buffer_;
    bool broken_ = false;
};

// One connection to the feed, from the TCP link coming up to it going.
class MqttSession
{
public:
    struct Event
    {
        enum class Kind
        {
            Up,             // CONNACK accepted
            Subscribed,     // SUBACK, every topic granted
            Refused,        // CONNACK refused, or a topic not granted: `why`
            Message,        // a PUBLISH: `topic`, `payload`
            Down,           // give up on this connection: `why`; close the socket
        } kind = Kind::Up;
        std::string topic;
        std::string payload;
        std::string why;
    };

    MqttSession(std::string clientId, std::vector<std::string> topics, uint16_t keepAliveS = 60);

    // The TCP connection is up: CONNECT goes out.
    void opened(uint64_t nowMs);
    void received(const uint8_t* data, size_t size, uint64_t nowMs);
    // A PINGREQ when the link has been quiet; Down when the server has
    // been silent for one and a half keep-alives.
    void tick(uint64_t nowMs);
    // The socket closed: ready for opened() again.
    void closed();
    // A clean goodbye, for quitting.
    void close();

    std::vector<uint8_t> takeOutgoing();
    std::vector<Event> takeEvents();

    bool up() const { return up_; }
    uint16_t keepAliveS() const { return keepAliveS_; }

private:
    void send(const std::vector<uint8_t>& bytes, uint64_t nowMs);
    void handle(const MqttPacket& packet, uint64_t nowMs);
    void down(const std::string& why);

    std::string clientId_;
    std::vector<std::string> topics_;
    uint16_t keepAliveS_;
    MqttReader reader_;
    std::vector<uint8_t> out_;
    std::vector<Event> events_;
    bool open_ = false;
    bool up_ = false;
    bool pingOut_ = false;
    uint16_t nextId_ = 1;
    uint64_t sentMs_ = 0;
    uint64_t heardMs_ = 0;
};

} // namespace spot
} // namespace ragtime

#endif
