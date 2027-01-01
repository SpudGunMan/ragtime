// Draws a layout (Layout.h) over a picture, and says where each item lies on
// it, which the editor's grips go by: what the window shows is what is sent.
//
// It follows SSTVAE's renderer (native/core/overlay/render, by Andrew Rodland
// (KC2G) and Jeff Baitis (AG7EW); see Layout.h) in what every field means,
// with the drawing done here rather than by Qt. Only the letters come from
// outside: the window's toolkit has the fonts, and hands over their shapes
// (Letters). So the same layout comes out the same on every system, but for
// its fonts.
#ifndef RAGTIME_OVERLAY_PAINT_H
#define RAGTIME_OVERLAY_PAINT_H

#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <string>
#include <vector>

#include "ragtime/overlay/Layout.h"
#include "ragtime/picture/Picture.h"

namespace ragtime::overlay
{

// Where an item lies, in the picture's pixels, before it is turned about its
// middle. An outline is inside it.
struct Box
{
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;

    double middleX() const { return x + width / 2.0; }
    double middleY() const { return y + height / 2.0; }
};

// The letters, from whoever has the fonts.
class Letters
{
public:
    virtual ~Letters() = default;

    // A line in the item's font with letters pixels tall (the font's size,
    // as SSTVAE has it): how far it runs, and how far the font goes above
    // and below the baseline.
    struct Size
    {
        double width = 0.0;
        double ascent = 0.0;
        double descent = 0.0;
    };
    virtual Size measure(const TextItem& style, double pixels, const std::string& line) = 0;

    // Lines drawn into width x height, each with its top left at x, y: how
    // much of each pixel the letters cover, 0 to 255, row by row.
    struct Line
    {
        std::string text;
        double x = 0.0;
        double y = 0.0;
    };
    virtual std::vector<uint8_t> draw(const TextItem& style, double pixels, const std::vector<Line>& lines,
                                      int width, int height)
        = 0;
};

// The picture an ImageItem names (a file, or LAST_RECEIVED), or nullptr.
using Pictures = std::function<std::shared_ptr<const picture::Image>(const std::string& source)>;

class Painter
{
public:
    explicit Painter(std::shared_ptr<Letters> letters, Pictures pictures = Pictures());
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // The layout over the picture; a picture missing is left out. The text's
    // fields are filled already (fill).
    picture::Image paint(const picture::Image& base, const Layout& layout);
    // Where an item lies on a picture width x height. Empty text has the box
    // of a space; a picture missing, one of 4 to 3.
    Box box(const Item& item, int width, int height);
    // The picture an item names, or nullptr.
    std::shared_ptr<const picture::Image> pictureOf(const ImageItem& item) const;

private:
    struct Shaped;
    struct Scaled;
    std::shared_ptr<const Shaped> shape(const TextItem& item, int width, int height);
    std::shared_ptr<const picture::Image> scaled(const ImageItem& item, int width, int height);

    std::shared_ptr<Letters> letters_;
    Pictures pictures_;
    // The last few texts drawn and pictures shrunk, for a drag's sake: only
    // their places change.
    std::list<std::shared_ptr<const Shaped>> shaped_;
    std::list<std::shared_ptr<const Scaled>> scaled_;
};

// "#rrggbb" or "#rgb"; false if it isn't.
struct Colour
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};
bool parseColour(const std::string& text, Colour& out);

} // namespace ragtime::overlay

#endif
