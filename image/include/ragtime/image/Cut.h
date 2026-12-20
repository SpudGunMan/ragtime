#ifndef RAGTIME_IMAGE_CUT_H
#define RAGTIME_IMAGE_CUT_H

#include <cstddef>
#include <cstdint>

namespace ragtime
{
namespace image
{

// How much of a coded picture to send so it fits budget bytes (Sends,
// Jeff 2026-12-19): both kinds Ragtime makes are progressive, any first
// part of them the whole picture, softer (docs/PROTOCOL.md, "Pictures";
// docs/PICTURE_CODEC.md, "Partial streams"), so a picture made for a fast
// gear goes in a slower one cut short, with no new encode. Every Ragtime
// that shows pictures decodes such a cut as it decodes one still coming.
//
// The whole length when it fits; else budget, if that much shows a
// picture: past a JPEG 2000 codestream's main header and its first tile
// part's header with some data, or a Cool-chic stream's headers, weights
// and grid table with some latents. 0 when budget can't hold that much,
// or the bytes are neither kind.
size_t cutToFit(const uint8_t* bytes, size_t length, uint64_t budget);

// The fewest bytes cutToFit would keep of these: the least a slower gear
// must carry. 0 if they are neither kind.
size_t smallestCut(const uint8_t* bytes, size_t length);

} // namespace image
} // namespace ragtime

#endif
