// The bench's PSKReporter (ragtime_fake_air --pskr PORT): on 127.0.0.1,
// a UDP port that takes Ragtime's reception reports and prints them
// decoded, and on the same port number an MQTT broker playing the feed at
// mqtt.pskreporter.info: it takes CONNECT and SUBSCRIBE, answers pings,
// passes each report it is sent to whoever subscribed to its receiver's
// reports, and now and then has a bot station "hear" each subscriber.
// docs/PSKREPORTER.md says how to point a Ragtime at it. POSIX only, like
// the fake hosts.
#ifndef RAGTIME_TESTS_FAKE_PSK_REPORTER_H
#define RAGTIME_TESTS_FAKE_PSK_REPORTER_H

#include "ragtime/spot/Mqtt.h"

#include <cstdint>
#include <string>
#include <vector>

class FakePskReporter
{
public:
    struct Station
    {
        std::string call;
        std::string locator;
    };

    // stations: the bots, who "hear" subscribers. Throws if the port is taken.
    FakePskReporter(int port, std::vector<Station> stations);
    ~FakePskReporter();

    void pump(uint64_t nowMs);

    // What came, for the tests.
    size_t datagrams() const { return datagrams_; }
    size_t reports() const { return reports_; }

    // Does an MQTT topic filter (+ and #) take a topic?
    static bool matches(const std::string& filter, const std::string& topic);

private:
    struct Client
    {
        int fd = -1;
        ragtime::spot::MqttReader reader;
        std::vector<std::string> filters;
        std::string heardCall;      // from a "pskr/filter/v2raw/+/+/<call>/#" filter
        uint64_t nextHeardMs = 0;
        bool closed = false;
    };

    void takeDatagrams(uint64_t nowMs);
    void serve(Client& c, uint64_t nowMs);
    void publish(const std::string& topic, const std::string& json);
    static void write(int fd, const std::vector<uint8_t>& bytes);

    int udp_ = -1;
    int listener_ = -1;
    std::vector<Client> clients_;
    std::vector<Station> stations_;
    size_t nextStation_ = 0;
    uint64_t sequence_ = 1;
    size_t datagrams_ = 0;
    size_t reports_ = 0;
};

#endif
