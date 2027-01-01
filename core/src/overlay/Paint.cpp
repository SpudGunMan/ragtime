#include "ragtime/overlay/Paint.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace ragtime::overlay
{

using picture::Image;

namespace
{

constexpr double PI = 3.14159265358979323846;

// The line under underlined text, of the letters' size.
constexpr double UNDERLINE_DROP = 0.09;
constexpr double UNDERLINE_THICK = 0.06;

// How many texts and pictures are kept ready.
constexpr size_t KEPT = 8;

// The most pixels a text is shaped in, its outline measured.
constexpr double MOST_SHAPED = 6.0e6;

double within(double v, double low, double high)
{
    return std::max(low, std::min(high, v));
}

int hexDigit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// A colour a little or all there, as light to add: its channels already
// times its alpha.
struct Ink
{
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double a = 0.0;

    void over(const Ink& below)
    {
        const double rest = 1.0 - a;
        r += below.r * rest;
        g += below.g * rest;
        b += below.b * rest;
        a += below.a * rest;
    }
    Ink times(double by) const { return Ink{r * by, g * by, b * by, a * by}; }
};

Ink inkOf(const Colour& c)
{
    return Ink{(double)c.r, (double)c.g, (double)c.b, 1.0};
}

Colour colourOr(const std::string& text, Colour fallback)
{
    Colour c;
    return parseColour(text, c) ? c : fallback;
}

constexpr Colour WHITE{255, 255, 255};
constexpr Colour BLACK{0, 0, 0};

// What a fill or an outline is at a point of its item's box.
class Fill
{
public:
    Fill() = default;
    Fill(const std::string& kind, const std::string& c1, const std::string& c2, double angle,
         const std::string& shape, double width, double height, Colour fallback)
    {
        from_ = inkOf(colourOr(c1, fallback));
        if (kind == "solid")
            kind_ = Solid;
        else if (kind == "gradient")
        {
            to_ = inkOf(colourOr(c2, BLACK));
            x_ = width / 2.0;
            y_ = height / 2.0;
            if (shape == "radial")
            {
                // Centred, the second colour at the corners.
                kind_ = Radial;
                reach_ = std::max(1.0, std::hypot(width, height) / 2.0);
            }
            else
            {
                // Along the angle, counter-clockwise from left to right, the
                // colours at the box's far edges that way.
                kind_ = Linear;
                ux_ = std::cos(angle * PI / 180.0);
                uy_ = -std::sin(angle * PI / 180.0);
                reach_ = (std::fabs(ux_) * width + std::fabs(uy_) * height) / 2.0;
                if (reach_ <= 0.0) reach_ = 1.0;
            }
        }
    }
    bool none() const { return kind_ == None; }
    Ink at(double x, double y) const
    {
        double t = 0.0;
        switch (kind_)
        {
            case None: return Ink();
            case Solid: return from_;
            case Linear: t = ((x - x_) * ux_ + (y - y_) * uy_) / (2.0 * reach_) + 0.5; break;
            case Radial: t = std::hypot(x - x_, y - y_) / reach_; break;
        }
        t = within(t, 0.0, 1.0);
        Ink ink = from_.times(1.0 - t);
        ink.r += to_.r * t;
        ink.g += to_.g * t;
        ink.b += to_.b * t;
        ink.a = 1.0;
        return ink;
    }

private:
    enum Kind
    {
        None,
        Solid,
        Linear,
        Radial
    };
    Kind kind_ = None;
    Ink from_, to_;
    double x_ = 0.0, y_ = 0.0, ux_ = 1.0, uy_ = 0.0, reach_ = 1.0;
};

// Lays something over the picture: box is where it lies before it is turned
// (degrees, counter-clockwise) about its middle, and ink(x, y) what it is at
// a point, from the box's top left. samples a side are taken in each pixel.
template <typename InkAt>
void stamp(Image& out, const Box& box, double rotation, int samples, InkAt ink)
{
    const double rad = rotation * PI / 180.0;
    const double c = std::cos(rad), s = std::sin(rad);
    const double mx = box.middleX(), my = box.middleY();
    const double hw = (std::fabs(c) * box.width + std::fabs(s) * box.height) / 2.0;
    const double hh = (std::fabs(s) * box.width + std::fabs(c) * box.height) / 2.0;
    const int x0 = (int)within(std::floor(mx - hw), 0, out.width);
    const int x1 = (int)within(std::ceil(mx + hw), 0, out.width);
    const int y0 = (int)within(std::floor(my - hh), 0, out.height);
    const int y1 = (int)within(std::ceil(my + hh), 0, out.height);
    const double share = 1.0 / (samples * samples);
    for (int y = y0; y < y1; y++)
    {
        uint8_t* p = out.row(y) + (size_t)x0 * 3;
        for (int x = x0; x < x1; x++, p += 3)
        {
            Ink sum;
            for (int j = 0; j < samples; j++)
            {
                const double dy = y + (j + 0.5) / samples - my;
                for (int i = 0; i < samples; i++)
                {
                    const double dx = x + (i + 0.5) / samples - mx;
                    // Turned back clockwise, to where it is on the item.
                    const double u = dx * c - dy * s + box.width / 2.0;
                    const double v = dx * s + dy * c + box.height / 2.0;
                    if (u < 0.0 || v < 0.0 || u >= box.width || v >= box.height) continue;
                    const Ink one = ink(u, v);
                    sum.r += one.r;
                    sum.g += one.g;
                    sum.b += one.b;
                    sum.a += one.a;
                }
            }
            if (sum.a <= 0.0) continue;
            sum = sum.times(share);
            const double rest = 1.0 - std::min(1.0, sum.a);
            p[0] = (uint8_t)std::lround(within(sum.r + p[0] * rest, 0.0, 255.0));
            p[1] = (uint8_t)std::lround(within(sum.g + p[1] * rest, 0.0, 255.0));
            p[2] = (uint8_t)std::lround(within(sum.b + p[2] * rest, 0.0, 255.0));
        }
    }
}

// Samples a side for a picture laid down: one when it lies straight, pixel
// on pixel, so it stays as sharp as it is.
int samplesFor(double rotation)
{
    return rotation == 0.0 ? 1 : 4;
}

// An anchor's letters say where across and down the item's box its x and y
// are: 0 for the left or top, 1 for the right or bottom.
double anchorAcross(const std::string& anchor)
{
    const char h = anchor.empty() ? 'l' : anchor[0];
    return h == 'm' ? 0.5 : h == 'r' ? 1.0 : 0.0;
}
double anchorDown(const std::string& anchor)
{
    const char v = anchor.size() > 1 ? anchor[1] : 'a';
    return v == 'm' ? 0.5 : (v == 'b' || v == 'd') ? 1.0 : 0.0;
}

// How far each pixel is from the nearest one covered at least half, squared:
// along the rows, then the columns (Felzenszwalb and Huttenlocher, "Distance
// Transforms of Sampled Functions", 2012).
void nearest(std::vector<float>& f, int count, size_t start, size_t step, std::vector<float>& line,
             std::vector<int>& at, std::vector<float>& from)
{
    line.resize((size_t)count);
    at.resize((size_t)count);
    from.resize((size_t)count + 1);
    for (int i = 0; i < count; i++) line[(size_t)i] = f[start + (size_t)i * step];
    constexpr float FAR = std::numeric_limits<float>::max();
    int k = -1;
    for (int q = 0; q < count; q++)
    {
        if (line[(size_t)q] >= FAR) continue;
        float s = -FAR;
        while (k >= 0)
        {
            const int v = at[(size_t)k];
            s = ((line[(size_t)q] + (float)q * (float)q) - (line[(size_t)v] + (float)v * (float)v))
                / (2.0f * (float)(q - v));
            if (s > from[(size_t)k]) break;
            k--;
        }
        if (k < 0) s = -FAR;
        k++;
        at[(size_t)k] = q;
        from[(size_t)k] = s;
        from[(size_t)k + 1] = FAR;
    }
    if (k < 0) return;
    int j = 0;
    for (int q = 0; q < count; q++)
    {
        while (from[(size_t)j + 1] < (float)q) j++;
        const float d = (float)(q - at[(size_t)j]);
        f[start + (size_t)q * step] = d * d + line[(size_t)at[(size_t)j]];
    }
}

std::vector<float> distances(const std::vector<uint8_t>& covered, int width, int height)
{
    std::vector<float> f(covered.size(), std::numeric_limits<float>::max());
    for (size_t i = 0; i < covered.size(); i++)
        if (covered[i] >= 128) f[i] = 0.0f;
    std::vector<float> line, from;
    std::vector<int> at;
    for (int y = 0; y < height; y++) nearest(f, width, (size_t)y * (size_t)width, 1, line, at, from);
    for (int x = 0; x < width; x++) nearest(f, height, (size_t)x, (size_t)width, line, at, from);
    return f;
}

Image inColour(const Image& in)
{
    if (in.channels == 3) return in;
    Image out = Image::blank(in.width, in.height, 3);
    for (size_t i = 0; i < in.pixels.size(); i++)
        for (size_t c = 0; c < 3; c++) out.pixels[i * 3 + c] = in.pixels[i];
    return out;
}

std::vector<std::string> linesOf(const std::string& text)
{
    std::vector<std::string> out(1);
    for (char c : text)
    {
        if (c == '\n')
            out.emplace_back();
        else
            out.back() += c;
    }
    return out;
}

} // namespace

bool parseColour(const std::string& text, Colour& out)
{
    if ((text.size() != 7 && text.size() != 4) || text[0] != '#') return false;
    int d[6];
    for (size_t i = 1; i < text.size(); i++)
    {
        const int v = hexDigit(text[i]);
        if (v < 0) return false;
        if (text.size() == 7)
            d[i - 1] = v;
        else
            d[(i - 1) * 2] = d[(i - 1) * 2 + 1] = v;
    }
    out = Colour{(uint8_t)(d[0] * 16 + d[1]), (uint8_t)(d[2] * 16 + d[3]), (uint8_t)(d[4] * 16 + d[5])};
    return true;
}

//-------------------------------------------------------------------------
// Text
//-------------------------------------------------------------------------

// A text's lines placed, in the picture's pixels from the first line's top
// left corner.
struct TextPlan
{
    double pixels = 1.0;            // the letters' size
    double stroke = 0.0;            // the outline, outside them
    double width = 0.0;
    double height = 0.0;
    double ascent = 0.0;
    double bottom = 0.0;            // the height, or the last underline if lower
    std::vector<Letters::Line> lines;
    std::vector<double> widths;
};

static TextPlan plan(Letters& letters, const TextItem& item, int canvasHeight)
{
    TextPlan p;
    p.pixels = std::max(1.0, item.size * canvasHeight);
    p.stroke = std::max(0.0, item.strokeWidth) * p.pixels;
    std::vector<std::string> lines = linesOf(item.text.empty() ? std::string(" ") : item.text);
    double ascent = 0.0, descent = 0.0;
    for (const std::string& line : lines)
    {
        const Letters::Size size = letters.measure(item, p.pixels, line.empty() ? " " : line);
        ascent = std::max(ascent, size.ascent);
        descent = std::max(descent, size.descent);
        p.widths.push_back(line.empty() ? 0.0 : size.width);
        p.width = std::max(p.width, p.widths.back());
    }
    const double step = ascent + descent + std::max(0.0, item.lineSpacing) * p.pixels;
    for (size_t i = 0; i < lines.size(); i++)
    {
        const double room = p.width - p.widths[i];
        const double x = item.align == "center" ? room / 2.0 : item.align == "right" ? room : 0.0;
        p.lines.push_back(Letters::Line{lines[i], x, step * (double)i});
    }
    p.ascent = ascent;
    p.height = ascent + descent + step * (double)(lines.size() - 1);
    p.bottom = p.height;
    if (item.underline)
        p.bottom = std::max(p.bottom, p.lines.back().y + ascent
                                          + p.pixels * UNDERLINE_DROP + std::max(1.0, p.pixels * UNDERLINE_THICK));
    return p;
}

static Box boxOf(const TextItem& item, const TextPlan& p, int width, int height)
{
    const double x = item.x * width - anchorAcross(item.anchor) * p.width;
    double y = item.y * height;
    if (item.anchor.size() > 1 && item.anchor[1] == 's')
        y -= p.ascent;
    else
        y -= anchorDown(item.anchor) * p.height;
    return Box{x - p.stroke, y - p.stroke, std::max(1.0, p.width + 2 * p.stroke),
               std::max(1.0, p.bottom + 2 * p.stroke)};
}

// A text's shape, finer than the picture by scale: how much its letters
// cover, and its outline.
struct Painter::Shaped
{
    std::string key;
    double scale = 1.0;
    double room = 0.0;              // round the box: slanted letters lean out
    int width = 0;
    int height = 0;
    std::vector<uint8_t> letters;
    std::vector<uint8_t> outline;   // empty for none
};

Painter::Painter(std::shared_ptr<Letters> letters, Pictures pictures)
    : letters_(std::move(letters))
    , pictures_(std::move(pictures))
{
}

Painter::~Painter() = default;

std::shared_ptr<const Painter::Shaped> Painter::shape(const TextItem& item, int width, int height)
{
    // All but its place, its turn and its colours.
    TextItem plain = item;
    plain.x = plain.y = plain.rotation = plain.fillAngle = 0.0;
    plain.anchor = plain.color = plain.strokeColor = plain.fillColor2 = plain.fillGradient = plain.fillKind = "";
    Layout one;
    one.items.emplace_back(plain);
    const std::string key = std::to_string(height) + write(one);
    for (auto it = shaped_.begin(); it != shaped_.end(); ++it)
    {
        if ((*it)->key != key) continue;
        shaped_.splice(shaped_.begin(), shaped_, it);
        return shaped_.front();
    }

    const TextPlan p = plan(*letters_, item, height);
    const Box box = boxOf(item, p, width, height);
    auto made = std::make_shared<Shaped>();
    made->key = key;
    // As fine as it can be, for the outline's sake, up to four times.
    made->room = std::ceil(p.pixels * 0.3);
    const double wide = box.width + 2 * made->room, high = box.height + 2 * made->room;
    made->scale = within(std::sqrt(MOST_SHAPED / (wide * high)), 0.1, 4.0);
    const double k = made->scale;
    const double in = p.stroke + made->room;
    made->width = std::max(1, (int)std::ceil(wide * k));
    made->height = std::max(1, (int)std::ceil(high * k));
    std::vector<Letters::Line> lines;
    for (const Letters::Line& line : p.lines)
        if (!line.text.empty()) lines.push_back({line.text, (line.x + in) * k, (line.y + in) * k});
    made->letters = letters_->draw(item, p.pixels * k, lines, made->width, made->height);
    made->letters.resize((size_t)made->width * (size_t)made->height);
    if (item.underline)
    {
        for (size_t i = 0; i < p.lines.size(); i++)
        {
            const double top = (p.lines[i].y + p.ascent + p.pixels * UNDERLINE_DROP + in) * k;
            const double thick = std::max(1.0, p.pixels * UNDERLINE_THICK) * k;
            const int y1 = std::min(made->height, (int)std::lround(top + thick));
            const int x0 = std::max(0, (int)std::lround((p.lines[i].x + in) * k));
            const int x1 = std::min(made->width, (int)std::lround((p.lines[i].x + p.widths[i] + in) * k));
            for (int y = std::max(0, (int)std::lround(top)); y < y1; y++)
                for (int x = x0; x < x1; x++)
                    made->letters[(size_t)y * (size_t)made->width + (size_t)x] = 255;
        }
    }
    if (p.stroke > 0.0)
    {
        const std::vector<float> far = distances(made->letters, made->width, made->height);
        made->outline.resize(far.size());
        const double reach = p.stroke * k;
        for (size_t i = 0; i < far.size(); i++)
            made->outline[i] = (uint8_t)std::lround(255.0 * within(reach + 0.5 - std::sqrt((double)far[i]), 0.0, 1.0));
    }
    shaped_.push_front(made);
    if (shaped_.size() > KEPT) shaped_.pop_back();
    return made;
}

//-------------------------------------------------------------------------
// Pictures
//-------------------------------------------------------------------------

struct Painter::Scaled
{
    std::shared_ptr<const Image> from;
    std::shared_ptr<const Image> to;
};

std::shared_ptr<const Image> Painter::pictureOf(const ImageItem& item) const
{
    std::shared_ptr<const Image> found = pictures_ && !item.source.empty() ? pictures_(item.source) : nullptr;
    return found && !found->empty() ? found : nullptr;
}

std::shared_ptr<const Image> Painter::scaled(const ImageItem& item, int width, int height)
{
    std::shared_ptr<const Image> from = pictureOf(item);
    if (!from) return nullptr;
    for (auto it = scaled_.begin(); it != scaled_.end(); ++it)
    {
        if ((*it)->from != from || (*it)->to->width != std::min(width, from->width)) continue;
        scaled_.splice(scaled_.begin(), scaled_, it);
        return scaled_.front()->to;
    }
    auto made = std::make_shared<Scaled>();
    made->from = from;
    // Shrunk as pictures are; made bigger as it is laid down.
    const int w = std::min(width, from->width);
    const int h = std::max(1, std::min(from->height, (int)std::lround((double)w * height / width)));
    made->to = std::make_shared<Image>(inColour(picture::downscale(*from, w, h)));
    scaled_.push_front(made);
    if (scaled_.size() > KEPT) scaled_.pop_back();
    return made->to;
}

//-------------------------------------------------------------------------
// The layout
//-------------------------------------------------------------------------

Box Painter::box(const Item& item, int width, int height)
{
    if (const TextItem* text = std::get_if<TextItem>(&item))
        return boxOf(*text, plan(*letters_, *text, height), width, height);

    double w = 0.0, h = 0.0, x = 0.0, y = 0.0;
    std::string anchor;
    if (const RectItem* rect = std::get_if<RectItem>(&item))
    {
        w = std::max(1.0, std::round(rect->width * width));
        h = std::max(1.0, std::round(rect->height * height));
        x = rect->x;
        y = rect->y;
        anchor = rect->anchor;
    }
    else
    {
        const ImageItem& image = std::get<ImageItem>(item);
        const std::shared_ptr<const Image> from = pictureOf(image);
        const double shape = from ? (double)from->height / from->width : 0.75;
        const double border = std::max(0.0, std::round(image.border * width));
        w = std::max(1.0, std::round(image.width * width));
        h = std::max(1.0, std::round(w * shape)) + 2 * border;
        w += 2 * border;
        x = image.x;
        y = image.y;
        anchor = image.anchor;
    }
    return Box{std::round(x * width - anchorAcross(anchor) * w), std::round(y * height - anchorDown(anchor) * h), w, h};
}

Image Painter::paint(const Image& base, const Layout& layout)
{
    if (base.empty() || layout.empty()) return base;
    Image out = inColour(base);
    for (const Item& item : layout.items)
    {
        const Box at = box(item, out.width, out.height);
        if (const TextItem* text = std::get_if<TextItem>(&item))
        {
            if (text->text.empty()) continue;
            const std::shared_ptr<const Shaped> shaped = shape(*text, out.width, out.height);
            // An unknown kind of fill is solid: text is there to be read.
            const std::string kind = text->fillKind == "none" || text->fillKind == "gradient" ? text->fillKind : "solid";
            const Fill fill(kind, text->color, text->fillColor2, text->fillAngle, text->fillGradient, at.width,
                            at.height, WHITE);
            const Ink stroke = inkOf(colourOr(text->strokeColor, BLACK));
            const double k = shaped->scale;
            const int samples = (int)within(std::ceil(k), 1, 4);
            const double room = shaped->room;
            const Box all{at.x - room, at.y - room, at.width + 2 * room, at.height + 2 * room};
            stamp(out, all, text->rotation, samples, [&](double u, double v) {
                const int x = std::min(shaped->width - 1, (int)(u * k));
                const int y = std::min(shaped->height - 1, (int)(v * k));
                const size_t i = (size_t)y * (size_t)shaped->width + (size_t)x;
                const double letter = shaped->letters[i] / 255.0;
                const double line = shaped->outline.empty() ? 0.0 : shaped->outline[i] / 255.0;
                if (letter <= 0.0 && line <= 0.0) return Ink();
                // Outline only: hollow, the letters' insides left clear.
                if (fill.none()) return stroke.times(line * (1.0 - letter));
                Ink ink = fill.at(u - room, v - room).times(letter);
                ink.over(stroke.times(line));
                return ink;
            });
        }
        else if (const RectItem* rect = std::get_if<RectItem>(&item))
        {
            const Fill fill(rect->fillKind, rect->fillColor, rect->fillColor2, rect->fillAngle, rect->fillGradient,
                            at.width, at.height, WHITE);
            const double thick = std::max(0.0, rect->strokeWidth * out.width);
            const Fill stroke(thick > 0.0 ? rect->strokeKind : std::string("none"), rect->strokeColor,
                              rect->strokeColor2, rect->strokeAngle, rect->strokeGradient, at.width, at.height, WHITE);
            if (fill.none() && stroke.none()) continue;
            stamp(out, at, rect->rotation, 4, [&](double u, double v) {
                const double in = std::min(std::min(u, v), std::min(at.width - u, at.height - v));
                return !stroke.none() && in < thick ? stroke.at(u, v) : fill.at(u, v);
            });
        }
        else
        {
            const ImageItem& image = std::get<ImageItem>(item);
            const double border = std::max(0.0, std::round(image.border * out.width));
            const double w = at.width - 2 * border, h = at.height - 2 * border;
            const std::shared_ptr<const Image> shown = scaled(image, (int)w, (int)h);
            if (!shown) continue;
            const Ink edge = inkOf(colourOr(image.borderColor, WHITE));
            const double opacity = within(image.opacity, 0.0, 1.0);
            const double sx = shown->width / w, sy = shown->height / h;
            stamp(out, at, image.rotation, samplesFor(image.rotation), [&](double u, double v) {
                u -= border;
                v -= border;
                if (u < 0.0 || v < 0.0 || u >= w || v >= h) return edge.times(opacity);
                // Between the four pixels round it.
                const double x = within(u * sx - 0.5, 0.0, shown->width - 1.0);
                const double y = within(v * sy - 0.5, 0.0, shown->height - 1.0);
                const int xi = (int)x, yi = (int)y;
                const int xn = std::min(xi + 1, shown->width - 1), yn = std::min(yi + 1, shown->height - 1);
                const double fx = x - xi, fy = y - yi;
                double c[3];
                for (int i = 0; i < 3; i++)
                {
                    const double top = shown->row(yi)[xi * 3 + i] * (1 - fx) + shown->row(yi)[xn * 3 + i] * fx;
                    const double low = shown->row(yn)[xi * 3 + i] * (1 - fx) + shown->row(yn)[xn * 3 + i] * fx;
                    c[i] = top * (1 - fy) + low * fy;
                }
                return Ink{c[0], c[1], c[2], 1.0}.times(opacity);
            });
        }
    }
    return out;
}

} // namespace ragtime::overlay
