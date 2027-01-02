#include "ragtime/ear/BandHistory.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "ragtime/ear/Passbands.h"

namespace ragtime
{
namespace ear
{

namespace
{

constexpr uint64_t ROW_MS = 1000 / BandHistory::ROWS_PER_SECOND;
// Sound comes in lumps, so a row's time is the last one's and a fifth of a
// second, leaning a little to the clock; further off than this and the
// sound had stopped.
constexpr double STRAY_MS = 600.0;
constexpr double LEAN = 1.0 / 16;
// How fast the noise's level is followed, a row: down in two seconds or so,
// as the Ear's, but up in half a minute. A Data2G burst fills the passband,
// so a level that followed it up would fade it out and black out the noise
// after it, which shows on a picture three minutes long.
constexpr double FLOOR_DOWN = 0.1;
constexpr double FLOOR_UP = 1.0 / 150;

void put16(std::vector<uint8_t>& out, uint32_t v)
{
    out.push_back((uint8_t)v);
    out.push_back((uint8_t)(v >> 8));
}

void put32(std::vector<uint8_t>& out, uint32_t v)
{
    put16(out, v & 0xffff);
    put16(out, v >> 16);
}

// Decimal digits to a uint32, or nothing.
std::optional<uint32_t> number(const std::string& text)
{
    if (text.empty() || text.size() > 10) return std::nullopt;
    uint64_t v = 0;
    for (char c : text)
    {
        if (c < '0' || c > '9') return std::nullopt;
        v = v * 10 + (uint64_t)(c - '0');
    }
    if (v > 0xffffffffull) return std::nullopt;
    return (uint32_t)v;
}

} // namespace

BandHistory::BandHistory(uint32_t run)
    : run_(run == 0 ? 1 : run)
    , spectrum_(48000, 2.0 * ROWS_PER_SECOND)
{
}

void BandHistory::push(const float* samples, std::size_t n, int rate, bool transmitting, uint64_t nowMs)
{
    if (rate != spectrum_.rate())
    {
        spectrum_.setRate(rate);
        half_.clear();
    }
    for (std::vector<float>& row : spectrum_.push(samples, n))
    {
        if (half_.empty())
        {
            half_ = std::move(row);
            halfTransmitting_ = transmitting;
            continue;
        }
        add(half_, row, transmitting || halfTransmitting_, nowMs);
        half_.clear();
    }
}

void BandHistory::clear()
{
    rows_.clear();
    rows_.shrink_to_fit();
    floorDb_.reset();
    pause();
}

void BandHistory::pause()
{
    half_.clear();
    // The spectrum's window holds sound from before: start it afresh.
    const int rate = spectrum_.rate();
    spectrum_ = Spectrum(rate, 2.0 * ROWS_PER_SECOND);
}

void BandHistory::add(const std::vector<float>& a, const std::vector<float>& b, bool transmitting, uint64_t nowMs)
{
    std::vector<float> db(Spectrum::BINS);
    for (int i = 0; i < Spectrum::BINS; i++)
        db[(std::size_t)i] = (float)(10.0 * std::log10((std::pow(10.0, a[(std::size_t)i] / 10.0) +
                                                        std::pow(10.0, b[(std::size_t)i] / 10.0)) / 2));
    if (!transmitting || !floorDb_)
    {
        const Passband pass = data2gPassband(false);
        const double quiet = Spectrum::quietLevel(db, TOP_HZ, pass.lowHz, pass.highHz);
        // Our own sending is no noise: a level taken from it, for want of
        // any other, goes at the first row without it.
        floorDb_ = floorDb_ && !floorOurs_ ? *floorDb_ + (quiet - *floorDb_) * (quiet < *floorDb_ ? FLOOR_DOWN : FLOOR_UP)
                                           : quiet;
        floorOurs_ = transmitting;
    }

    Row row;
    row.number = ++last_;
    row.transmitting = transmitting;
    row.atMs = nowMs;
    if (lastMs_)
    {
        const double expected = (double)(*lastMs_ + ROW_MS);
        const double off = (double)nowMs - expected;
        if (std::fabs(off) < STRAY_MS) row.atMs = (uint64_t)std::llround(expected + off * LEAN);
        // Never back, whatever the clock does.
        row.atMs = std::max(row.atMs, *lastMs_ + 1);
    }
    lastMs_ = row.atMs;
    if (!startMs_) startMs_ = row.atMs;
    row.grey.resize(Spectrum::BINS);
    for (int i = 0; i < Spectrum::BINS; i++)
    {
        const double t = (db[(std::size_t)i] - (*floorDb_ - BELOW_DB)) / (RANGE_DB + BELOW_DB);
        row.grey[(std::size_t)i] = (uint8_t)std::lround(255.0 * std::max(0.0, std::min(1.0, t)));
    }
    rows_.push_back(std::move(row));
    while (rows_.size() > (std::size_t)(ROWS_PER_SECOND * SECONDS) ||
           rows_.front().atMs + (uint64_t)SECONDS * 1000 < rows_.back().atMs)
        rows_.pop_front();
}

std::optional<BandHistory::Ask> BandHistory::ask(const std::string& key)
{
    if (key.compare(0, 2, "w:") != 0) return std::nullopt;
    const std::size_t colon = key.find(':', 2);
    if (colon == std::string::npos) return std::nullopt;
    const std::optional<uint32_t> run = number(key.substr(2, colon - 2)), after = number(key.substr(colon + 1));
    if (!run || !after) return std::nullopt;
    return Ask{*run, *after};
}

std::vector<uint8_t> BandHistory::since(const Ask& ask) const
{
    const bool all = ask.run != run_;
    std::size_t from = 0;
    while (!all && from < rows_.size() && rows_[from].number <= ask.after) from++;
    // The first two bytes before the reserve, not pushed after it: GCC 15 at
    // -O3 takes that first push for a bad free (-Wfree-nonheap-object).
    std::vector<uint8_t> out{VERSION, (uint8_t)ROWS_PER_SECOND};
    out.reserve(HEADER_BYTES + (rows_.size() - from) * ROW_BYTES);
    put16(out, (uint32_t)Spectrum::BINS);
    put16(out, (uint32_t)TOP_HZ);
    put32(out, run_);
    put32(out, from < rows_.size() ? rows_[from].number : last_ + 1);
    for (; from < rows_.size(); from++)
    {
        const Row& row = rows_[from];
        put32(out, (uint32_t)(row.atMs - *startMs_));
        out.push_back(row.transmitting ? TRANSMITTING : 0);
        out.insert(out.end(), row.grey.begin(), row.grey.end());
    }
    return out;
}

} // namespace ear
} // namespace ragtime
