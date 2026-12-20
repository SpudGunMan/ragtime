#include "ragtime/image/Cut.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "ragtime/image/CoolChic.h"
#include "ragtime/picture/Picture.h"

namespace ragtime
{
namespace image
{

namespace
{

// Past the headers, this much of the first data, so a cut shows more than
// a grey field: about a thumbnail's first layer in JPEG 2000, and the
// coarsest grids' latents in Cool-chic.
constexpr size_t FIRST_DATA = 96;

// Where a JPEG 2000 codestream's first tile part's data starts: past its
// SOT marker segment and the SOD after it. 0 if it can't be found.
size_t codestreamData(const uint8_t* bytes, size_t length)
{
    if (!picture::isCodestream(bytes, length)) return 0;
    // Marker segments from after SOC: each FFxx then a 2-byte length.
    size_t at = 2;
    while (at + 4 <= length)
    {
        if (bytes[at] != 0xFF) return 0;
        const uint8_t marker = bytes[at + 1];
        if (marker == 0x93) return at + 2;                  // SOD: the data follows
        const size_t segment = ((size_t)bytes[at + 2] << 8) | bytes[at + 3];
        if (segment < 2) return 0;
        at += 2 + segment;
    }
    return 0;
}

size_t coolchicData(const uint8_t* bytes, size_t length)
{
    // The headers are in the first few dozen bytes, and say where the
    // latents start; fed only those, the decoder decodes nothing.
    coolchic::Decoder decoder;
    decoder.feed(bytes, std::min<size_t>(length, 512));
    const size_t start = decoder.latentStart();
    if (start == 0 || decoder.architecture() == nullptr) return 0;
    // The grid table, a byte or so a grid, comes first.
    return start + decoder.gridCount() * 2;
}

} // namespace

size_t smallestCut(const uint8_t* bytes, size_t length)
{
    if (bytes == nullptr || length == 0) return 0;
    size_t data = picture::isCodestream(bytes, length) ? codestreamData(bytes, length) : coolchicData(bytes, length);
    if (data == 0) return 0;
    const size_t least = picture::isCodestream(bytes, length)
                             ? std::max<size_t>(data + FIRST_DATA, (size_t)picture::MIN_PICTURE_BYTES)
                             : data + FIRST_DATA;
    return std::min(length, least);
}

size_t cutToFit(const uint8_t* bytes, size_t length, uint64_t budget)
{
    const size_t least = smallestCut(bytes, length);
    if (least == 0) return 0;
    if (budget >= length) return length;
    if (budget < least) return 0;
    return (size_t)budget;
}

} // namespace image
} // namespace ragtime
