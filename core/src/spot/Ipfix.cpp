#include "ragtime/spot/Ipfix.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ragtime
{
namespace spot
{

namespace
{

// PSKReporter's fields (pskdev's attribute table, 30351.n).
constexpr uint16_t SENDER_CALLSIGN = 1;
constexpr uint16_t RECEIVER_CALLSIGN = 2;
constexpr uint16_t SENDER_LOCATOR = 3;
constexpr uint16_t RECEIVER_LOCATOR = 4;
constexpr uint16_t FREQUENCY = 5;
constexpr uint16_t SNR = 6;
constexpr uint16_t DECODER_SOFTWARE = 8;
constexpr uint16_t ANTENNA = 9;
constexpr uint16_t MODE = 10;
constexpr uint16_t INFORMATION_SOURCE = 11;
// IPFIX's own flowStartSeconds.
constexpr uint16_t FLOW_START_SECONDS = 150;

constexpr uint16_t VARIABLE = 0xffff;
constexpr uint16_t VERSION = 10;
constexpr uint16_t TEMPLATE_SET = 2;
constexpr uint16_t OPTIONS_TEMPLATE_SET = 3;
constexpr size_t HEADER = 16;

void put16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v >> 8));
    out.push_back(static_cast<uint8_t>(v));
}

void put32(std::vector<uint8_t>& out, uint32_t v)
{
    put16(out, static_cast<uint16_t>(v >> 16));
    put16(out, static_cast<uint16_t>(v));
}

void set16(std::vector<uint8_t>& out, size_t at, uint16_t v)
{
    out[at] = static_cast<uint8_t>(v >> 8);
    out[at + 1] = static_cast<uint8_t>(v);
}

// A field specifier: the enterprise bit and number on PSKReporter's own
// fields, never on IPFIX's.
void field(std::vector<uint8_t>& out, uint16_t id, uint16_t length, bool enterprise = true)
{
    put16(out, enterprise ? static_cast<uint16_t>(0x8000 | id) : id);
    put16(out, length);
    if (enterprise) put32(out, ENTERPRISE);
}

// Zeros to the next multiple of four, at a set's end only.
void pad(std::vector<uint8_t>& out, size_t setStart)
{
    while ((out.size() - setStart) % 4 != 0) out.push_back(0);
}

// The set's length, now that it is complete.
void closeSet(std::vector<uint8_t>& out, size_t setStart)
{
    set16(out, setStart + 2, static_cast<uint16_t>(out.size() - setStart));
}

int8_t clampSnr(int dB)
{
    return static_cast<int8_t>(std::clamp(dB, -128, 127));
}

} // namespace

void putString(std::vector<uint8_t>& out, const std::string& text)
{
    size_t n = std::min<size_t>(text.size(), 254);
    // Never cut a UTF-8 character in two.
    if (n < text.size())
    {
        while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xc0) == 0x80) n--;
    }
    out.push_back(static_cast<uint8_t>(n));
    out.insert(out.end(), text.begin(), text.begin() + static_cast<std::ptrdiff_t>(n));
}

std::vector<uint8_t> IpfixWriter::templateSets(bool withAntenna)
{
    std::vector<uint8_t> out;

    // The receiver: an options template, its first field the scope.
    size_t start = out.size();
    put16(out, OPTIONS_TEMPLATE_SET);
    put16(out, 0);
    put16(out, RECEIVER_TEMPLATE);
    put16(out, withAntenna ? 4 : 3);
    put16(out, 1);
    field(out, RECEIVER_CALLSIGN, VARIABLE);
    field(out, RECEIVER_LOCATOR, VARIABLE);
    field(out, DECODER_SOFTWARE, VARIABLE);
    if (withAntenna) field(out, ANTENNA, VARIABLE);
    pad(out, start);
    closeSet(out, start);

    // The senders: callsign, frequency, S/N, mode, source, locator, time.
    // No IMD: Data2G gives none, and a made-up 0 would say something.
    start = out.size();
    put16(out, TEMPLATE_SET);
    put16(out, 0);
    put16(out, SENDER_TEMPLATE);
    put16(out, 7);
    field(out, SENDER_CALLSIGN, VARIABLE);
    field(out, FREQUENCY, 4);
    field(out, SNR, 1);
    field(out, MODE, VARIABLE);
    field(out, INFORMATION_SOURCE, 1);
    field(out, SENDER_LOCATOR, VARIABLE);
    field(out, FLOW_START_SECONDS, 4, false);
    pad(out, start);
    closeSet(out, start);
    return out;
}

std::vector<uint8_t> IpfixWriter::receiverSet(const Receiver& receiver)
{
    std::vector<uint8_t> out;
    put16(out, RECEIVER_TEMPLATE);
    put16(out, 0);
    putString(out, receiver.callsign);
    putString(out, receiver.locator);
    putString(out, receiver.software);
    if (!receiver.antenna.empty()) putString(out, receiver.antenna);
    pad(out, 0);
    closeSet(out, 0);
    return out;
}

std::vector<uint8_t> IpfixWriter::senderRecord(const Report& report, bool test)
{
    std::vector<uint8_t> out;
    putString(out, report.callsign);
    put32(out, static_cast<uint32_t>(std::min<uint64_t>(report.frequencyHz, 0xffffffffu)));
    out.push_back(static_cast<uint8_t>(clampSnr(report.snrDb)));
    putString(out, report.mode);
    out.push_back(test ? SOURCE_AUTOMATIC | SOURCE_TEST : SOURCE_AUTOMATIC);
    putString(out, report.locator);
    put32(out, report.atSeconds);
    return out;
}

size_t IpfixWriter::fits(const Receiver& receiver, const std::vector<Report>& reports, size_t first,
                         bool withTemplates)
{
    size_t used = HEADER + receiverSet(receiver).size() + 4 + 3;   // the sender set's header, and its padding at worst
    if (withTemplates) used += templateSets(!receiver.antenna.empty()).size();
    size_t n = 0;
    for (size_t i = first; i < reports.size(); i++)
    {
        size_t record = senderRecord(reports[i], false).size();
        if (used + record > MAX_DATAGRAM) break;
        used += record;
        n++;
    }
    return n;
}

std::vector<uint8_t> IpfixWriter::datagram(const Receiver& receiver, const std::vector<Report>& reports,
                                           uint32_t nowSeconds, bool withTemplates, bool test)
{
    std::vector<uint8_t> out;
    put16(out, VERSION);
    put16(out, 0);
    put32(out, nowSeconds);
    put32(out, sequence_);
    put32(out, observationId_);

    if (withTemplates)
    {
        std::vector<uint8_t> t = templateSets(!receiver.antenna.empty());
        out.insert(out.end(), t.begin(), t.end());
    }
    std::vector<uint8_t> r = receiverSet(receiver);
    out.insert(out.end(), r.begin(), r.end());
    uint32_t records = 1;

    if (!reports.empty())
    {
        size_t start = out.size();
        put16(out, SENDER_TEMPLATE);
        put16(out, 0);
        for (const Report& report : reports)
        {
            std::vector<uint8_t> s = senderRecord(report, test);
            out.insert(out.end(), s.begin(), s.end());
            records++;
        }
        pad(out, start);
        closeSet(out, start);
    }

    set16(out, 2, static_cast<uint16_t>(out.size()));
    sequence_ += records;
    return out;
}

namespace
{

struct Cursor
{
    const std::vector<uint8_t>& b;
    size_t at;
    size_t end;

    bool has(size_t n) const { return at + n <= end; }
    uint8_t u8() { return b[at++]; }
    uint16_t u16()
    {
        uint16_t v = static_cast<uint16_t>(b[at] << 8 | b[at + 1]);
        at += 2;
        return v;
    }
    uint32_t u32()
    {
        uint32_t hi = u16();
        return hi << 16 | u16();
    }
    bool str(std::string& out)
    {
        if (!has(1)) return false;
        size_t n = u8();
        if (n == 255 || !has(n)) return false;
        out.assign(b.begin() + static_cast<std::ptrdiff_t>(at), b.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
        return true;
    }
};

bool fail(std::string* error, const char* why)
{
    if (error != nullptr) *error = why;
    return false;
}

} // namespace

bool decodeDatagram(const std::vector<uint8_t>& bytes, Decoded& out, std::string* error)
{
    Decoded d;
    Cursor c{bytes, 0, bytes.size()};
    if (!c.has(HEADER)) return fail(error, "shorter than the header");
    if (c.u16() != VERSION) return fail(error, "not IPFIX version 10");
    if (c.u16() != bytes.size()) return fail(error, "the header's length is wrong");
    d.exportSeconds = c.u32();
    d.sequence = c.u32();
    d.observationId = c.u32();
    bool receiver = false;
    while (c.at < bytes.size())
    {
        if (!c.has(4)) return fail(error, "a cut set header");
        size_t start = c.at;
        uint16_t id = c.u16();
        uint16_t length = c.u16();
        if (length < 4 || start + length > bytes.size()) return fail(error, "a set's length is wrong");
        if (length % 4 != 0) return fail(error, "a set isn't padded to four bytes");
        Cursor s{bytes, c.at, start + length};
        if (id == OPTIONS_TEMPLATE_SET)
        {
            d.templates = true;
            if (!s.has(6) || s.u16() != RECEIVER_TEMPLATE) return fail(error, "an unknown options template");
        }
        else if (id == TEMPLATE_SET)
        {
            d.templates = true;
            if (!s.has(4) || s.u16() != SENDER_TEMPLATE || s.u16() != 7) return fail(error, "an unknown template");
        }
        else if (id == RECEIVER_TEMPLATE)
        {
            if (!s.str(d.receiver.callsign) || !s.str(d.receiver.locator) || !s.str(d.receiver.software))
                return fail(error, "a cut receiver record");
            // An antenna, unless only the zeros of padding are left (the
            // template saying so may have come in an earlier datagram).
            if (s.has(1) && bytes[s.at] != 0 && !s.str(d.receiver.antenna))
                return fail(error, "a cut receiver record");
            receiver = true;
        }
        else if (id == SENDER_TEMPLATE)
        {
            // Records until only padding is left: none is under 13 bytes.
            while (s.end - s.at >= 13)
            {
                Report r;
                if (!s.str(r.callsign) || !s.has(5)) return fail(error, "a cut sender record");
                r.frequencyHz = s.u32();
                r.snrDb = static_cast<int8_t>(s.u8());
                if (!s.str(r.mode) || !s.has(1)) return fail(error, "a cut sender record");
                d.sources.push_back(s.u8());
                if (!s.str(r.locator) || !s.has(4)) return fail(error, "a cut sender record");
                r.atSeconds = s.u32();
                d.reports.push_back(std::move(r));
            }
        }
        else
        {
            return fail(error, "an unknown set");
        }
        c.at = start + length;
    }
    if (!receiver) return fail(error, "no receiver record");
    out = std::move(d);
    return true;
}

} // namespace spot
} // namespace ragtime
