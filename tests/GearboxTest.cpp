// The gearshift model. The figures here are placeholders made up to
// exercise each rule, not Data2G's.
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/gearbox/Gearbox.h"
#include "ragtime/gearbox/Submodes.h"

using namespace ragtime::gearbox;

namespace
{

// Calm, 2.4 kHz: p-fsk-2 beats p-fsk-1 at the same S/N, p-fsk-3 is beaten
// on both counts, p-qpsk-1 and polar-p1 are best modes too close to the gear
// below to be gears, and p-64qam is added as the top gear. Good, 2.4 kHz:
// p-16qam-b is the fastest but too close to p-16qam, so it takes its place.
// ack-fast and n4-ack-1 would win everything if they were allowed.
using Threshold = std::optional<double>;
constexpr std::nullopt_t NEVER = std::nullopt;

// Name, width, speed, and the S/N it needs on a Calm, Good, Poor and
// Disturbed path, as MODES gives them.
std::vector<HostMode> placeholderModes()
{
    return {
        {"p-fsk-1", 500, 30, {-12.0, -3.0, -7.0, -8.0}},
        {"p-fsk-2", 500, 40, {-12.0, -3.0, -7.0, -8.0}},
        {"p-fsk-3", 500, 35, {-11.0, -2.0, -6.0, -7.0}},
        {"p-200", 200, 20, {-8.0, 1.0, -2.0, 2.0}},
        {"p-qpsk-1", 1200, 70, {-9.0, 0.0, -4.0, -5.0}},
        {"p-qpsk-2", 1200, 100, {-7.0, 2.0, -2.0, -2.0}},
        {"polar-p1", 1200, 150, {-6.0, NEVER, NEVER, NEVER}},
        {"p-16qam", 2300, 400, {0.0, 6.0, 5.0, 4.0}},
        {"p-16qam-b", 2400, 450, {NEVER, 8.0, NEVER, NEVER}},
        {"p-64qam", 2400, 600, {5.0, NEVER, 12.0, 11.0}},
        {"ack-fast", 2400, 10000, {-20.0, -20.0, -20.0, -20.0}},
        {"n4-ack-1", 200, 5000, {-20.0, -20.0, -20.0, -20.0}},
    };
}

SubmodeTable tableOf(const std::vector<HostMode>& modes)
{
    SubmodeTable table;
    for (const HostMode& mode : modes)
        if (table.setFacts(mode.name, mode.widthHz, mode.bitsPerSecond))
            for (Path path : ALL_PATHS)
                table.setThreshold(mode.name, path, mode.threshold[static_cast<int>(path)]);
    return table;
}

SubmodeTable placeholderTable()
{
    return tableOf(placeholderModes());
}

std::string names(const std::vector<Gear>& ladder)
{
    std::string out;
    for (const Gear& gear : ladder)
        out += (out.empty() ? "" : " ") + gear.mode;
    return out;
}

std::string names(const std::vector<const Submode*>& modes)
{
    std::string out;
    for (const Submode* mode : modes)
        out += (out.empty() ? "" : " ") + mode->name;
    return out;
}

void testTable()
{
    SubmodeTable table = placeholderTable();
    CHECK_EQ(table.modes().size(), 10u);  // the ack- modes left out
    CHECK(table.find("ack-fast") == nullptr);
    CHECK(table.find("n4-ack-1") == nullptr);

    const Submode* polar = table.find("polar-p1");
    CHECK(polar != nullptr);
    if (polar)
    {
        CHECK_EQ(polar->widthHz, 1200);
        CHECK(polar->modulation == Modulation::Polar);
        CHECK(polar->thresholdOn(Path::Calm) == Threshold(-6.0));
        CHECK(!polar->thresholdOn(Path::Good));
    }

    CHECK(table.setThreshold("polar-p1", Path::Good, -1.0));
    CHECK(table.find("polar-p1")->thresholdOn(Path::Good) == Threshold(-1.0));
    CHECK(!table.setThreshold("ack-fast", Path::Good, -1.0));
    CHECK(!table.add(Submode{"ack-1f", 1200, Modulation::Other, 222, {}}));

    CHECK(table.setFacts("w48-64l-r2/3", 2400, 6556.0));
    CHECK(table.find("w48-64l-r2/3")->modulation == Modulation::Qam64);
    CHECK(table.find("w48-64l-r2/3")->hasFacts());
    CHECK(!table.setFacts("n10-ack-4f", 500, 55.0));

    // Speeds from MODES airtimes: 116-byte codewords, 64 at most, 1.21 s
    // for one and 37.50 s for all.
    CHECK(std::fabs(payloadBitsPerSecond(116, 64, 1.21, 37.50) - 1611.1) < 0.5);
    CHECK_EQ(payloadBitsPerSecond(116, 1, 1.21, 1.21), 0.0);
    CHECK_EQ(payloadBitsPerSecond(0, 64, 1.21, 37.50), 0.0);
    CHECK_EQ(payloadBitsPerSecond(116, 64, 37.50, 1.21), 0.0);

    CHECK(modulationOf("fsk16r25-r1/3") == Modulation::Fsk);
    CHECK(modulationOf("polar-k96-f4") == Modulation::Polar);
    CHECK(modulationOf("n10-256l-r3/4") == Modulation::Qam256);
    CHECK(modulationOf("w48-16qam-r1/2") == Modulation::Qam16);
    CHECK(modulationOf("n4-qpsk-r1/3") == Modulation::Qpsk);
    CHECK(modulationOf("something-new") == Modulation::Other);
    // The single-carrier modes name the constellation's points.
    CHECK(modulationOf("sc24-4-r1/12") == Modulation::Qpsk);
    CHECK(modulationOf("sc24-4-r1/4") == Modulation::Qpsk);
    CHECK(modulationOf("sc24-8-r2/3") == Modulation::Psk8);
    CHECK(modulationOf("sc24-16-r3/4") == Modulation::Qam16);
    CHECK(modulationOf("sc24-32-r3/4") == Modulation::Qam32);
    CHECK(modulationOf("sc24-64-r5/6") == Modulation::Qam64);
    CHECK(modulationOf("sc28-16-r2/3") == Modulation::Qam16);
    CHECK(modulationOf("sc24-5-r1/2") == Modulation::Other);
    CHECK(modulationOf("sc24") == Modulation::Other);
    CHECK(modulationOf("sc24-16") == Modulation::Other);
    CHECK(modulationOf("scx-16-r1/2") == Modulation::Other);
    CHECK_EQ(std::string(modulationLabel(Modulation::Psk8)), std::string("8-PSK"));
    CHECK_EQ(std::string(modulationLabel(Modulation::Qam32)), std::string("32-QAM"));
    CHECK_EQ(modulationColour(Modulation::Polar), 0xa16207u);
}

void testLadders()
{
    const SubmodeTable table = placeholderTable();

    CHECK_EQ(names(bestModes(table, Path::Calm, 2400)),
             std::string("p-fsk-2 p-qpsk-1 p-qpsk-2 polar-p1 p-16qam p-64qam"));
    CHECK_EQ(names(gearLadder(table, Path::Calm, 2400)),
             std::string("p-fsk-2 p-qpsk-2 p-16qam p-64qam"));
    CHECK_EQ(names(gearLadder(table, Path::Good, 2400)),
             std::string("p-fsk-2 p-qpsk-2 p-16qam-b"));
    CHECK_EQ(names(gearLadder(table, Path::Calm, 1200)),
             std::string("p-fsk-2 p-qpsk-2 polar-p1"));
    CHECK_EQ(names(gearLadder(table, Path::Calm, 500)), std::string("p-fsk-2"));
    CHECK_EQ(names(gearLadder(table, Path::Calm, 200)), std::string("p-200"));
    CHECK(gearLadder(table, Path::Calm, 100).empty());
    CHECK(gearLadder(SubmodeTable(), Path::Calm, 2400).empty());

    const std::vector<Gear> ladder = gearLadder(table, Path::Poor, 2400);
    CHECK_EQ(names(ladder), std::string("p-fsk-2 p-qpsk-2 p-16qam p-64qam"));
    CHECK_EQ(ladder.size(), 4u);
    if (ladder.size() == 4)
    {
        CHECK_EQ(ladder[0].number, 1);
        CHECK_EQ(ladder[3].number, 4);
        CHECK_EQ(ladder[2].threshold, 5.0);  // the Poor path's figure
        CHECK_EQ(ladder[2].widthHz, 2300);
        CHECK(ladder[2].modulation == Modulation::Qam16);
        CHECK_EQ(gearLabel(ladder[2]), std::string("Gear K4C"));
    }

    CHECK_EQ(widthCapHz(Width::Hz1200), 1200);
    CHECK_EQ(std::string(widthLabel(Width::Hz1200)), std::string("1.2 kHz"));
    CHECK_EQ(std::string(widthLabel(Width::Hz2400)), std::string("2.4 kHz"));
    CHECK_EQ(std::string(pathLabel(Path::Disturbed)), std::string("Disturbed"));
    CHECK(pathFromKey("mpp") == std::optional<Path>(Path::Poor));
    CHECK(!pathFromKey("hf"));
}

void testAuto()
{
    const std::vector<Gear> ladder = gearLadder(placeholderTable(), Path::Calm, 2400);
    // Thresholds -12, -7, 0, +5 dB; Auto keeps 3 dB in hand.
    CHECK_EQ(autoGearIndex(ladder, 3.5), 2);
    CHECK_EQ(autoGearIndex(ladder, 3.0), 2);  // exactly on the margin fits
    CHECK_EQ(autoGearIndex(ladder, 2.9), 1);
    CHECK_EQ(autoGearIndex(ladder, -30.0), 0);  // nothing fits: gear 1
    CHECK_EQ(autoGearIndex(ladder, 30.0), 3);
    CHECK_EQ(autoGearIndex(ladder, 3.0, 0.0), 2);
    CHECK_EQ(autoGearIndex(ladder, 5.0, 0.0), 3);
    CHECK_EQ(autoGearIndex({}, 10.0), -1);

    CHECK_EQ(dbShort(0.0, 1.0), 2.0);
    CHECK_EQ(dbShort(-7.0, 1.0), -5.0);

    PathSnr snr;
    CHECK(!snr.average());
    for (double dB : {100.0, 1.0, 2.0, 3.0, 4.0, 5.0})
        snr.record(dB);
    snr.record(std::nan(""));
    CHECK_EQ(snr.count(), PathSnr::BURSTS);
    CHECK(snr.average() == std::optional<double>(3.0));  // the 100 dB burst rolled off
    snr.clear();
    CHECK(!snr.average());
}

void testFormatting()
{
    CHECK_EQ(secondsPerKilobyte(8192.0), 1.0);
    CHECK_EQ(secondsPerKilobyte(0.0), 0.0);
    CHECK_EQ(formatDuration(secondsPerKilobyte(8222.0)), std::string("1.0 s"));
    CHECK_EQ(formatDuration(9.94), std::string("9.9 s"));
    CHECK_EQ(formatDuration(9.96), std::string("10 s"));
    CHECK_EQ(formatDuration(secondsPerKilobyte(319.0)), std::string("26 s"));
    CHECK_EQ(formatDuration(secondsPerKilobyte(32.0)), std::string("4 min 16 s"));
    CHECK_EQ(formatSpeed(138.9), std::string("139 bit/s"));
    CHECK_EQ(formatSpeed(72.5), std::string("72 bit/s"));
    CHECK_EQ(formatDb(1.125), std::string("+1.1 dB"));
    CHECK_EQ(formatDb(-3.0), std::string("\xE2\x88\x92" "3.0 dB"));
    CHECK_EQ(formatDb(-0.04), std::string("+0.0 dB"));
}

void testNames()
{
    // The letter: A at -12.5 dB, 1.25 dB a letter, K at 0, clamped to A..Z.
    CHECK_EQ(snrLetter(-12.5), 'A');
    CHECK_EQ(snrLetter(-20.0), 'A');
    CHECK_EQ(snrLetter(-11.875), 'B');  // halves go up
    CHECK_EQ(snrLetter(-5.0), 'G');
    CHECK_EQ(snrLetter(0.0), 'K');
    CHECK_EQ(snrLetter(0.6), 'K');
    CHECK_EQ(snrLetter(0.7), 'L');
    CHECK_EQ(snrLetter(18.75), 'Z');
    CHECK_EQ(snrLetter(40.0), 'Z');

    // The speed: bit/s below 100, then hundreds (C), then thousands (k).
    CHECK_EQ(speedShorthand(0.0), std::string());
    CHECK_EQ(speedShorthand(-5.0), std::string());
    CHECK_EQ(speedShorthand(29.4), std::string("29"));
    CHECK_EQ(speedShorthand(72.5), std::string("72"));  // as formatSpeed rounds
    CHECK_EQ(speedShorthand(99.4), std::string("99"));
    CHECK_EQ(speedShorthand(99.6), std::string("1C"));
    CHECK_EQ(speedShorthand(149.0), std::string("1C"));
    CHECK_EQ(speedShorthand(151.0), std::string("2C"));
    CHECK_EQ(speedShorthand(949.0), std::string("9C"));
    CHECK_EQ(speedShorthand(950.0), std::string("1k"));
    CHECK_EQ(speedShorthand(8222.0), std::string("8k"));
    CHECK_EQ(speedShorthand(12600.0), std::string("13k"));

    const std::map<std::string, std::string> placeholder = shortNames(placeholderTable());
    CHECK_EQ(placeholder.at("p-fsk-1"), std::string("A30"));
    CHECK_EQ(placeholder.at("p-fsk-3"), std::string("B35"));
    CHECK_EQ(placeholder.at("p-qpsk-2"), std::string("E1C"));
    CHECK_EQ(placeholder.at("polar-p1"), std::string("F2C"));
    CHECK_EQ(placeholder.at("p-16qam"), std::string("K4C"));
    CHECK_EQ(placeholder.at("p-64qam"), std::string("O6C"));
    CHECK(placeholder.count("p-16qam-b") == 0);  // no Calm figure, no name
    CHECK(placeholder.count("ack-fast") == 0);

    // Ties: the harder mode moves up a letter until its name is free. t-b
    // and t-a need the same S/N, so the slower t-a is the harder one.
    const SubmodeTable table = tableOf({
        {"t-a", 200, 200, {-5.0, NEVER, NEVER, NEVER}},
        {"t-b", 200, 220, {-5.0, NEVER, NEVER, NEVER}},
        {"t-c", 500, 210, {-4.5, NEVER, NEVER, NEVER}},
        {"t-d", 500, 190, {-2.6, NEVER, NEVER, NEVER}},
        {"t-y", 2300, 8000, {30.0, NEVER, NEVER, NEVER}},
        {"t-z", 2300, 8100, {31.0, NEVER, NEVER, NEVER}},
    });
    const std::map<std::string, std::string> tied = shortNames(table);
    CHECK_EQ(tied.at("t-b"), std::string("G2C"));
    CHECK_EQ(tied.at("t-a"), std::string("H2C"));
    CHECK_EQ(tied.at("t-c"), std::string("I2C"));
    CHECK_EQ(tied.at("t-d"), std::string("J2C"));  // I2C, its own, went to t-c
    CHECK_EQ(tied.at("t-y"), std::string("Z8k"));
    CHECK(tied.count("t-z") == 0);  // would pass Z

    std::vector<Gear> ladder = gearLadder(placeholderTable(), Path::Calm, 2400);
    CHECK_EQ(ladder[2].name, std::string("K4C"));
    CHECK_EQ(gearLabel(ladder[2]), std::string("Gear K4C"));
    ladder[2].name.clear();
    CHECK_EQ(gearLabel(ladder[2]), std::string("Gear p-16qam"));
}

void testGearshift()
{
    Gearshift shift;
    CHECK(!shift.current());
    CHECK(shift.ladder().empty());

    shift.setHostModes(placeholderModes());
    CHECK(shift.hostThresholds());
    CHECK(shift.width() == Width::Hz2400);
    CHECK(shift.path() == Path::Calm);
    CHECK(!shift.isAuto());
    CHECK_EQ(shift.ladder().size(), 4u);
    CHECK_EQ(shift.current()->number, 1);
    CHECK_EQ(shift.current()->name, std::string("A40"));
    CHECK_EQ(shift.shortName("p-16qam"), std::string("K4C"));
    CHECK_EQ(shift.shortName("n4-ack-1"), std::string("n4-ack-1"));
    CHECK_EQ(shift.shortName("p-16qam-b"), std::string("p-16qam-b"));

    CHECK(shift.selectGear(3));
    CHECK(!shift.selectGear(0));
    CHECK(!shift.selectGear(5));
    CHECK_EQ(shift.current()->mode, std::string("p-16qam"));

    // Narrower: p-16qam is gone, so the fastest gear no faster than it.
    shift.setWidth(Width::Hz1200);
    CHECK_EQ(shift.current()->mode, std::string("polar-p1"));
    // Wider again: polar-p1 isn't a gear on 2.4 kHz, so no shift up.
    shift.setWidth(Width::Hz2400);
    CHECK_EQ(shift.current()->mode, std::string("p-qpsk-2"));
    // A path where the chosen mode is still a gear keeps it.
    shift.setPath(Path::Good);
    CHECK_EQ(shift.current()->mode, std::string("p-qpsk-2"));
    CHECK_EQ(shift.current()->number, 2);
    shift.setPath(Path::Calm);

    // Auto with no S/N reports keeps the chosen gear.
    shift.setAuto(true);
    CHECK(!shift.suggestion());
    CHECK_EQ(shift.current()->mode, std::string("p-qpsk-2"));
    shift.setPathSnr(8.0, 2, "W1AW");
    CHECK(shift.pathSnr() == std::optional<double>(8.0));
    CHECK_EQ(shift.snrBursts(), 2u);
    CHECK_EQ(shift.snrFrom(), std::string("W1AW"));
    CHECK_EQ(shift.suggestion()->mode, std::string("p-64qam"));
    CHECK_EQ(shift.current()->mode, std::string("p-64qam"));
    CHECK_EQ(shift.chosen()->mode, std::string("p-qpsk-2"));
    // Picking a gear by hand turns Auto off; the suggestion stays.
    CHECK(shift.selectGear(1));
    CHECK(!shift.isAuto());
    CHECK_EQ(shift.current()->mode, std::string("p-fsk-2"));
    CHECK_EQ(shift.suggestion()->mode, std::string("p-64qam"));
    shift.setPathSnr(std::nullopt);
    CHECK(!shift.suggestion());
    CHECK_EQ(shift.snrBursts(), 0u);

    // The host's list again, other modes and figures in it.
    shift.selectGear(2);
    shift.setHostModes({{"p-fsk-1", 500, 31, {-12.0, -3.0, -7.0, -8.0}},
                        {"p-qpsk-1", 1200, 70, {-9.0, 0.0, -4.0, -5.0}},
                        {"p-16qam", 2300, 390, {-1.0, NEVER, NEVER, NEVER}},
                        {"p-new", 2300, 0, {-9.0, -9.0, -9.0, -9.0}},  // no speed: never a gear
                        {"n4-ack-1", 200, 5000, {-20.0, -20.0, -20.0, -20.0}}});
    CHECK_EQ(names(shift.ladder()), std::string("p-fsk-1 p-qpsk-1 p-16qam"));
    CHECK(shift.usable().find("n4-ack-1") == nullptr);
    CHECK_EQ(shift.current()->mode, std::string("p-qpsk-1"));
    CHECK_EQ(shift.ladder()[2].bitsPerSecond, 390.0);
    CHECK_EQ(shift.ladder()[2].threshold, -1.0);
    CHECK_EQ(shift.ladder()[0].name, std::string("A31"));
    CHECK_EQ(shift.ladder()[2].name, std::string("J4C"));
    CHECK_EQ(shift.shortName("p-fsk-2"), std::string("p-fsk-2"));  // not offered now

    // A modem that gives no thresholds, and one gone: no gears.
    shift.setHostModes({{"kiss", 2300, 390, {}}});
    CHECK(!shift.hostThresholds());
    CHECK(shift.ladder().empty());
    CHECK(!shift.current());
    shift.setHostModes({});
    CHECK(shift.ladder().empty());
    CHECK(shift.usable().empty());
    shift.setHostModes(placeholderModes());
    CHECK_EQ(shift.ladder().size(), 4u);

    // The 500 Hz switch caps the ladder but keeps the chosen width.
    shift.setNarrowOnly(true);
    CHECK(shift.narrowOnly());
    CHECK(shift.width() == Width::Hz2400);
    CHECK(shift.effectiveWidth() == Width::Hz500);
    CHECK_EQ(names(shift.ladder()), std::string("p-fsk-2"));
    shift.setWidth(Width::Hz200);  // narrower than the cap: taken as it is
    CHECK(shift.effectiveWidth() == Width::Hz200);
    CHECK_EQ(names(shift.ladder()), std::string("p-200"));
    shift.setWidth(Width::Hz2400);
    shift.setNarrowOnly(false);
    CHECK(shift.effectiveWidth() == Width::Hz2400);
    CHECK_EQ(shift.ladder().size(), 4u);
    // And choosing 500 Hz by hand leaves the switch alone.
    shift.setWidth(Width::Hz500);
    CHECK(!shift.narrowOnly());

    // Any mode, off the ladder: it holds while drawn within the width.
    shift.setWidth(Width::Hz2400);
    shift.setAuto(true);
    CHECK(shift.selectMode("polar-p1"));
    CHECK(!shift.isAuto());
    CHECK_EQ(shift.chosenMode(), std::string("polar-p1"));
    CHECK_EQ(shift.current()->mode, std::string("polar-p1"));
    CHECK_EQ(shift.current()->number, 0);
    shift.setWidth(Width::Hz200);  // too wide now: the ladder's pick stands in
    CHECK_EQ(shift.current()->mode, std::string("p-200"));
    shift.setWidth(Width::Hz2400);  // and the chosen mode comes back
    CHECK_EQ(shift.current()->mode, std::string("polar-p1"));
    // A mode that is a gear selects that gear.
    CHECK(shift.selectMode("p-16qam"));
    CHECK_EQ(shift.current()->number, 3);
    CHECK(!shift.selectMode("no-such-mode"));
    CHECK(shift.selectGear(1));
    CHECK(shift.chosenMode().empty());
    CHECK_EQ(shift.current()->mode, std::string("p-fsk-2"));
}

void testSingleCarrier()
{
    CHECK(isSingleCarrierMode("sc24-4-r1/12"));
    CHECK(isSingleCarrierMode("sc28-16-r2/3"));
    CHECK(!isSingleCarrierMode("w48-16qam-r1/2"));
    CHECK(!isSingleCarrierMode("something-new"));

    // Better than every other mode, and still no gear: the ladders and
    // Auto's picks are as without them.
    std::vector<HostMode> modes = placeholderModes();
    modes.push_back({"sc24-4-r1/3", 2400, 300, {-12.5, -4.0, -8.0, -9.0}});
    modes.push_back({"sc24-64-r5/6", 2400, 900, {4.0, 5.0, 4.0, 3.0}});
    Gearshift plain, shift;
    plain.setHostModes(placeholderModes());
    shift.setHostModes(modes);
    for (Path path : ALL_PATHS)
    {
        plain.setPath(path);
        shift.setPath(path);
        CHECK_EQ(names(shift.ladder()), names(plain.ladder()));
        shift.setPathSnr(30.0, 3, "W1AW");
        plain.setPathSnr(30.0, 3, "W1AW");
        CHECK_EQ(shift.suggestion()->mode, plain.suggestion()->mode);
    }
    shift.setPath(Path::Calm);
    shift.setPathSnr(std::nullopt);
    CHECK(shift.usable().find("sc24-4-r1/3") != nullptr);  // drawn all the same

    // The operator can pick one.
    CHECK(shift.selectMode("sc24-4-r1/3"));
    CHECK_EQ(shift.current()->mode, std::string("sc24-4-r1/3"));
    CHECK_EQ(shift.current()->number, 0);
    // Auto doesn't keep it, with no S/N yet or with one, and turning Auto
    // off brings it back.
    shift.setAuto(true);
    CHECK_EQ(shift.current()->mode, std::string("p-qpsk-2"));
    shift.setPathSnr(30.0, 3, "W1AW");
    CHECK_EQ(shift.current()->mode, std::string("p-64qam"));
    shift.setAuto(false);
    CHECK_EQ(shift.current()->mode, std::string("sc24-4-r1/3"));
    // Any other mode off the ladder stays under Auto until an S/N comes.
    shift.setPathSnr(std::nullopt);
    CHECK(shift.selectMode("polar-p1"));
    shift.setAuto(true);
    CHECK_EQ(shift.current()->mode, std::string("polar-p1"));
}

} // namespace

void testDial()
{
    // A log scale from 16 to 10000 bit/s, ticks five times apart.
    auto near = [](double a, double b) { return std::fabs(a - b) < 1e-9; };
    CHECK(near(dialPosition(16), 0.0));
    CHECK(near(dialPosition(80), 0.25));
    CHECK(near(dialPosition(400), 0.5));
    CHECK(near(dialPosition(2000), 0.75));
    CHECK(near(dialPosition(10000), 1.0));
    // Off the scale stops at the ends; no speed rests at the left.
    CHECK(near(dialPosition(5), 0.0));
    CHECK(near(dialPosition(50000), 1.0));
    CHECK(near(dialPosition(0), 0.0));
    CHECK(near(dialPosition(-1), 0.0));
    CHECK(near(dialPosition(std::nan("")), 0.0));
    // Faster always points further round.
    CHECK(dialPosition(29) < dialPosition(200));
    CHECK(dialPosition(200) < dialPosition(8000));
}

int main()
{
    testDial();
    testTable();
    testLadders();
    testAuto();
    testFormatting();
    testNames();
    testGearshift();
    testSingleCarrier();
    return ragtime_test::finish();
}
