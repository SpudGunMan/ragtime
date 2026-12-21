#include "ragtime/gearbox/Submodes.h"
#include "ragtime/Translate.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ragtime::gearbox
{

const char* pathLabel(Path path)
{
    switch (path)
    {
    case Path::Calm: return RT_N_("Calm");
    case Path::Good: return RT_N_("Good");
    case Path::Poor: return RT_N_("Poor");
    case Path::Disturbed: return RT_N_("Disturbed");
    }
    return "";
}

const char* pathKey(Path path)
{
    switch (path)
    {
    case Path::Calm: return "awgn";
    case Path::Good: return "mpg";
    case Path::Poor: return "mpp";
    case Path::Disturbed: return "mpd";
    }
    return "";
}

std::optional<Path> pathFromKey(const std::string& key)
{
    for (Path path : ALL_PATHS)
    {
        if (key == pathKey(path))
            return path;
    }
    return std::nullopt;
}

Modulation modulationOf(const std::string& modeName)
{
    // fsk16r25-r1/3, qpsk-r1/5, n4-16qam-r1/3, w48-64l-r2/3,
    // n10-256l-r3/4, polar-k96-f4.
    auto has = [&modeName](const char* part) { return modeName.find(part) != std::string::npos; };
    if (modeName.compare(0, 6, "polar-") == 0)
        return Modulation::Polar;
    if (has("fsk"))
        return Modulation::Fsk;
    if (has("256l") || has("256qam"))
        return Modulation::Qam256;
    if (has("64l") || has("64qam"))
        return Modulation::Qam64;
    if (has("16qam"))
        return Modulation::Qam16;
    if (has("qpsk"))
        return Modulation::Qpsk;
    return Modulation::Other;
}

const char* modulationLabel(Modulation modulation)
{
    switch (modulation)
    {
    case Modulation::Fsk: return "FSK";
    case Modulation::Qpsk: return "QPSK";
    case Modulation::Qam16: return "16-QAM";
    case Modulation::Qam64: return "64-QAM";
    case Modulation::Qam256: return "256-QAM";
    case Modulation::Polar: return "Polar";
    case Modulation::Other: return RT_N_("Other");
    }
    return "";
}

std::uint32_t modulationColour(Modulation modulation)
{
    switch (modulation)
    {
    case Modulation::Fsk: return 0x0f766e;
    case Modulation::Qpsk: return 0x1f5fbf;
    case Modulation::Qam16: return 0x7c3aed;
    case Modulation::Qam64: return 0xb8326b;
    case Modulation::Qam256: return 0x9a3412;
    case Modulation::Polar: return 0xa16207;
    case Modulation::Other: return 0x5b6370;
    }
    return 0x5b6370;
}

bool isArqControlMode(const std::string& name)
{
    // Narrow ones carry a prefix too: n4-ack-8f.
    return name.find("ack-") != std::string::npos;
}

double payloadBitsPerSecond(int bytesPerCodeword, int maxCodewords, double secondsAtOne,
                            double secondsAtMax)
{
    if (bytesPerCodeword <= 0 || maxCodewords <= 1 || !(secondsAtMax > secondsAtOne))
        return 0.0;
    const double secondsPerCodeword = (secondsAtMax - secondsAtOne) / (maxCodewords - 1);
    return bytesPerCodeword * 8.0 / secondsPerCodeword;
}

namespace
{

bool nameBefore(const Submode& mode, const std::string& name)
{
    return mode.name < name;
}

} // namespace

bool SubmodeTable::setFacts(const std::string& name, int widthHz, double bitsPerSecond)
{
    if (name.empty() || isArqControlMode(name))
        return false;
    if (!find(name))
    {
        Submode mode;
        mode.name = name;
        mode.modulation = modulationOf(name);
        add(std::move(mode));
    }
    auto at = std::lower_bound(modes_.begin(), modes_.end(), name, nameBefore);
    at->widthHz = widthHz;
    at->bitsPerSecond = bitsPerSecond;
    return true;
}

bool SubmodeTable::add(Submode mode)
{
    if (mode.name.empty() || isArqControlMode(mode.name))
        return false;
    auto at = std::lower_bound(modes_.begin(), modes_.end(), mode.name, nameBefore);
    if (at != modes_.end() && at->name == mode.name)
        *at = std::move(mode);
    else
        modes_.insert(at, std::move(mode));
    return true;
}

const Submode* SubmodeTable::find(const std::string& name) const
{
    auto at = std::lower_bound(modes_.begin(), modes_.end(), name, nameBefore);
    if (at != modes_.end() && at->name == name)
        return &*at;
    return nullptr;
}

bool SubmodeTable::setThreshold(const std::string& name, Path path, std::optional<double> dB)
{
    auto at = std::lower_bound(modes_.begin(), modes_.end(), name, nameBefore);
    if (at == modes_.end() || at->name != name)
        return false;
    at->threshold[static_cast<int>(path)] = dB;
    return true;
}

} // namespace ragtime::gearbox
