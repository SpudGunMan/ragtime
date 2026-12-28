// BandHistory: the last three minutes of what the radio hears, for a phone
// seated at this station (docs/ANDROID.md, "The waterfall"; Jeff,
// 2026-12-27). It takes the sound card's samples and keeps a row of greys
// every fifth of a second, 0 to 4 kHz in Spectrum::BINS steps, with a
// Spectrum of its own, so the Ear's speed and span never touch it.
//
// A row is two of the spectrum's, a tenth of a second apart, averaged as
// power, so no sound falls between rows. Its greys are the Ear's
// colours' scale: from BELOW_DB under the band's noise (0) to RANGE_DB over
// it (255), the noise followed slowly, and not while we transmit.
//
// The rows go to the phone as they are kept, 8 bits a step, uncompressed:
// noise doesn't pack. Each has a number, one more than the last, so the
// phone asks only for those it lacks and a gap in the Wi-Fi fills itself
// in, and a time, so a gap in the sound shows as one.
//
// Not locked: the owner locks it, as it feeds it on the sound's own thread.
#ifndef RAGTIME_EAR_BAND_HISTORY_H
#define RAGTIME_EAR_BAND_HISTORY_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "ragtime/ear/Spectrum.h"

namespace ragtime
{
namespace ear
{

class BandHistory
{
public:
    static constexpr int ROWS_PER_SECOND = 5;
    static constexpr int SECONDS = 180;
    static constexpr double TOP_HZ = Spectrum::DEFAULT_TOP_HZ;
    static constexpr double RANGE_DB = 50.0;
    static constexpr double BELOW_DB = 6.0;

    // run names this history among others (never 0), so a phone that comes
    // back to a Ragtime started afresh doesn't take its rows for the old ones.
    explicit BandHistory(uint32_t run);

    void push(const float* samples, std::size_t n, int rate, bool transmitting, uint64_t nowMs);
    // The rows dropped and their memory with them; the numbers go on.
    void clear();
    // The sound stops: what comes next starts a row of its own.
    void pause();

    std::size_t rows() const { return rows_.size(); }
    uint32_t run() const { return run_; }

    // What a phone asks for, "w:RUN:AFTER": the rows after number AFTER of
    // the run RUN, "w:0:0" for all there are. Nothing when it is neither.
    struct Ask
    {
        uint32_t run = 0;
        uint32_t after = 0;
    };
    static std::optional<Ask> ask(const std::string& key);

    // The rows a phone lacks, all of them when it names another run. Little-
    // endian: u8 version (1), u8 rows a second, u16 steps in a row, u16 the
    // top in Hz, u32 the run, u32 the first row's number; then each row,
    // u32 its time in ms on a clock of the run's own, u8 flags (1: we were
    // transmitting) and a byte a step, 0 Hz first.
    static constexpr uint8_t VERSION = 1;
    static constexpr std::size_t HEADER_BYTES = 14;
    static constexpr std::size_t ROW_BYTES = 5 + Spectrum::BINS;
    static constexpr uint8_t TRANSMITTING = 1;
    std::vector<uint8_t> since(const Ask& ask) const;

private:
    struct Row
    {
        uint32_t number = 0;
        uint64_t atMs = 0;
        bool transmitting = false;
        std::vector<uint8_t> grey;
    };
    void add(const std::vector<float>& a, const std::vector<float>& b, bool transmitting, uint64_t nowMs);

    uint32_t run_;
    uint32_t last_ = 0;                 // the newest row's number
    Spectrum spectrum_;
    std::vector<float> half_;           // the first of a row's two
    bool halfTransmitting_ = false;
    std::deque<Row> rows_;
    std::optional<uint64_t> startMs_;   // when the run's clock began
    std::optional<uint64_t> lastMs_;    // the newest row's time on ours
    std::optional<double> floorDb_;     // the band's noise, followed
    bool floorOurs_ = false;            // taken while we transmitted
};

} // namespace ear
} // namespace ragtime

#endif
