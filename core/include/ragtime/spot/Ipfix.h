// PSKReporter's reception reports as IPFIX (RFC 7011) datagrams, the one
// way PSKReporter takes them: UDP to report.pskreporter.info, port 4739
// (https://pskreporter.info/pskdev). docs/PSKREPORTER.md has the bytes.
//
// A datagram is a 16-byte message header, the two templates when they are
// due, one receiver record (who listened: us) and a sender record for each
// station heard. Every field is big-endian; strings are a length byte and
// UTF-8. The fields are PSKReporter's own (enterprise 30351), but the time
// heard, which is IPFIX's flowStartSeconds (element 150).
//
// No sockets and no clock: the caller passes the time and sends the bytes.
#ifndef RAGTIME_SPOT_IPFIX_H
#define RAGTIME_SPOT_IPFIX_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ragtime
{
namespace spot
{

// PSKReporter's private enterprise number, and the template ids
// (pskdev's own: any number from 256 up will do, kept the same for the
// run, as the server caches templates by our address and port).
constexpr uint32_t ENTERPRISE = 30351;
constexpr uint16_t RECEIVER_TEMPLATE = 0x9992;
constexpr uint16_t SENDER_TEMPLATE = 0x9993;

// Room in one datagram, header included: under a 1500-byte Ethernet
// frame with IPv4 or IPv6 and UDP headers to spare.
constexpr size_t MAX_DATAGRAM = 1400;

// Who listened: us.
struct Receiver
{
    std::string callsign;
    std::string locator;        // as the operator gives it, four or six characters
    std::string software;       // "Ragtime 0.5.0"
    std::string antenna;        // free text; the receiver template leaves it out when empty
};

// One station heard.
struct Report
{
    std::string callsign;
    uint64_t frequencyHz = 0;   // the signal's centre on the air
    int snrDb = 0;              // clamped to a signed byte when written
    std::string mode;           // "DATA2G"
    uint32_t atSeconds = 0;     // Unix time it was heard
    std::string locator;        // the station's own, from the air; may be empty
};

// informationSource: 1, "automatically extracted" (2 would mark a QSO);
// 0x80 marks a test, for the test listener.
constexpr uint8_t SOURCE_AUTOMATIC = 1;
constexpr uint8_t SOURCE_TEST = 0x80;

class IpfixWriter
{
public:
    // observationId: random, the same for the whole run.
    explicit IpfixWriter(uint32_t observationId) : observationId_(observationId) {}

    // One datagram with the receiver record and these reports, all of
    // which must fit (see fits()). With templates, the template sets go
    // first. The header's sequence number counts the data records sent
    // before this datagram, the receiver records too, as RFC 7011 counts.
    std::vector<uint8_t> datagram(const Receiver& receiver, const std::vector<Report>& reports, uint32_t nowSeconds,
                                  bool withTemplates, bool test);

    // How many of the reports, from the first, fit one datagram.
    static size_t fits(const Receiver& receiver, const std::vector<Report>& reports, size_t first,
                       bool withTemplates);

    uint32_t sequence() const { return sequence_; }
    uint32_t observationId() const { return observationId_; }

    // The pieces, for the tests and fits(): the template sets, a receiver
    // data set and one sender record (without its set header).
    static std::vector<uint8_t> templateSets(bool withAntenna);
    static std::vector<uint8_t> receiverSet(const Receiver& receiver);
    static std::vector<uint8_t> senderRecord(const Report& report, bool test);

private:
    uint32_t observationId_;
    uint32_t sequence_ = 0;
};

// A datagram read back, for the bench's fake PSKReporter and the tests.
// It knows only the layout IpfixWriter writes.
struct Decoded
{
    uint32_t exportSeconds = 0;
    uint32_t sequence = 0;
    uint32_t observationId = 0;
    bool templates = false;     // template sets came with it
    Receiver receiver;
    std::vector<Report> reports;
    std::vector<uint8_t> sources;   // each report's informationSource
};

// False, with the reason in *error, for bytes that aren't one.
bool decodeDatagram(const std::vector<uint8_t>& bytes, Decoded& out, std::string* error);

// A string as IPFIX carries it in a variable-length field: a length byte
// and the bytes, cut to 254 (255 would start a three-byte length).
void putString(std::vector<uint8_t>& out, const std::string& text);

} // namespace spot
} // namespace ragtime

#endif
