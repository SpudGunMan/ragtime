// Plugins on Globus (docs/PLUGINS.md, "Globus"): the layers a plugin draws
// on the globe, read and checked from its globus.layer requests, their
// shapes on the earth, what the window shows of them and which one the
// pointer is on; and where the pointer is, as a plugin hears it. Nothing
// here touches wx: the app's GlobusView draws what this works out.
#ifndef RAGTIME_PLUGIN_GLOBUS_H
#define RAGTIME_PLUGIN_GLOBUS_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ragtime/globus/Globe.h"
#include "ragtime/json/Json.h"
#include "ragtime/plugin/Tab.h"

namespace ragtime::plugin
{

constexpr size_t MAX_GLOBUS_LAYERS = 4;         // a plugin's
constexpr size_t MAX_GLOBUS_MARKS = 500;        // in all of a plugin's layers
constexpr size_t MAX_GLOBUS_PLACES = 2000;      // in all of a plugin's layers
constexpr size_t MAX_GLOBUS_ID = 32;            // a layer's id, a mark's id
constexpr size_t MAX_GLOBUS_TITLE = 32;
constexpr size_t MAX_MARK_LABEL = 32;
constexpr size_t MAX_MARK_TIP = 80;
constexpr size_t MAX_MARK_POINTS = 64;          // a line's or an area's
constexpr double MIN_MARK_SIZE = 3.0, MAX_MARK_SIZE = 12.0, DEFAULT_MARK_SIZE = 5.0;
constexpr double MIN_MARK_WIDTH = 1.0, MAX_MARK_WIDTH = 4.0, DEFAULT_MARK_WIDTH = 1.5;
constexpr double MIN_RING_KM = 1.0, MAX_RING_KM = 20000.0;
// globus.hover: at most one in this long; the latest waits.
constexpr uint64_t HOVER_GAP_MS = 100;
// A click: the pointer moved no more than this many pixels between the
// press and the release.
constexpr double CLICK_SLOP_PX = 4.0;
// How near, in pixels, the pointer must be to a line or a dot to be on it.
constexpr double HIT_SLOP_PX = 3.0;
// A painted layer (docs/PLUGINS.md, "Painted layers"): its frames a
// second, and the most ops one frame may hold.
constexpr int MIN_PAINT_FPS = 1, MAX_PAINT_FPS = 30, DEFAULT_PAINT_FPS = 20;
constexpr size_t MAX_GLOBUS_PAINT_OPS = 20000;

struct GlobusMark
{
    enum class Kind
    {
        Point,
        Path,
        Line,
        Area,
        Ring,
        Square,
    };
    Kind kind = Kind::Point;
    // The places it was given, in order: a point's or ring's `at`; a
    // path's `from` and `to`; a line's or area's points; a square's four
    // corners, south-west first and round anticlockwise.
    std::vector<globus::LatLon> places;
    double km = 0.0;            // a ring's
    std::string locator;        // a square's, tidied
    std::string label;          // a point's
    double size = DEFAULT_MARK_SIZE;
    std::string id;
    Colour colour{0, 0, 0, 255, false, ThemeColour::Highlight};
    Colour fill{0, 0, 0, 255, true};
    double width = DEFAULT_MARK_WIDTH;
    bool dash = false;
    std::string tip;

    // Its shape on the earth, worked out once when read: the one point of a
    // point; the great circles of a path or line, in steps of at most 2°;
    // and the closed edge of an area, square or ring (the first point not
    // repeated at the end).
    std::vector<globus::Vec3> shape;
    bool closed() const { return kind == Kind::Area || kind == Kind::Ring || kind == Kind::Square; }
    // How many places it counts against MAX_GLOBUS_PLACES.
    size_t placeCount() const { return kind == Kind::Square ? 1 : places.size(); }
};

struct GlobusLayer
{
    std::string id;
    std::string title;
    bool visible = true;        // the plugin's wish; the operator's tick wins
    bool clicks = false;
    std::vector<GlobusMark> marks;
    // A painted layer holds no marks: the plugin paints it frame by frame,
    // in the window's pixels, fps times a second and whenever the globe
    // moves; above, over Ragtime's own marks (the sky), else where marks
    // go, under them.
    bool painted = false;
    int fps = DEFAULT_PAINT_FPS;
    bool above = false;
    size_t places() const;
};

const char* markKindName(GlobusMark::Kind kind);

// A place: {"locator": "CN85pm"} (2, 4 or 6 characters, the middle of the
// square) or {"lat": 45.5, "lon": -122.6}. False, with why, for anything
// else.
bool parseGlobusPlace(const json::Value& v, globus::LatLon& out, std::string& why);

// A Maidenhead field, square or subsquare (2, 4 or 6 characters, any
// case): its south-west and north-east corners. False for anything else.
bool locatorBounds(const std::string& locator, globus::LatLon& southWest, globus::LatLon& northEast);

// One mark, its shape worked out. False, with why, for anything out of
// shape or range.
bool parseGlobusMark(const json::Value& v, GlobusMark& out, std::string& why);

// globus.layer's params: the layer with its marks, or a painted layer
// (`paint`: {"fps", "above"}, and no marks). False, with why, when
// any of it is wrong; the limits across a plugin's layers are the
// caller's (GlobusLayers::set).
bool parseGlobusLayer(const json::Value& params, GlobusLayer& out, std::string& why);

// A plugin's layers, in the order first drawn.
class GlobusLayers
{
public:
    // Draws a layer, or draws it again in place. False, with why, when it
    // would be a layer too many, or too many marks or places in all: the
    // layers are then as they were.
    bool set(GlobusLayer layer, std::string& why);
    bool remove(const std::string& id);
    void clear() { layers_.clear(); }
    const std::vector<GlobusLayer>& all() const { return layers_; }
    const GlobusLayer* find(const std::string& id) const;
    bool empty() const { return layers_.empty(); }
    // Some layer of it asks for clicks.
    bool wantsClicks() const;

private:
    std::vector<GlobusLayer> layers_;
};

// One frame of a painted layer, as globus.paint tells the plugin: the
// window, the globe in it, the sun and the pointer.
struct GlobusFrame
{
    double width = 0.0, height = 0.0;   // the window, in pixels
    double scale = 1.0;                 // screen pixels a pixel
    globus::View view;                  // its attitude, and its radius in pixels
    globus::LatLon sun;                 // where the sun is overhead
    bool pointerIn = false;             // the pointer over the window, at x, y
    double x = 0.0, y = 0.0;
    bool held = false;                  // the globe held by the mouse
    uint64_t ms = 0;                    // when, by a clock that only goes forward
};

// globus.paint's params for a frame of a layer.
json::Value globusFrameValue(const std::string& layer, const GlobusFrame& frame);

// What the window shows of a mark, as GlobusView draws it: the lines to
// stroke, the outlines to fill (an area, square or ring with a fill), or
// the dot's middle (a point on the near side).
struct MarkOnScreen
{
    std::vector<globus::Outline> lines;
    std::vector<globus::Outline> fills;
    std::optional<globus::Point> dot;
};
MarkOnScreen markOnScreen(const GlobusMark& mark, const globus::View& view, const globus::Window& window);

// Whether the pointer at p is on the mark as drawn: within HIT_SLOP_PX of
// a dot or a line, or inside an area, square or ring.
bool markHit(const GlobusMark& mark, const MarkOnScreen& drawn, const globus::Point& p);

// Where the pointer is on the globe, as a plugin hears it in
// globus.clicked, globus.hover and the globe's menu.invoked. `off`: not
// over the globe (hover only).
struct GlobusSpot
{
    bool off = true;
    double lat = 0.0, lon = 0.0;    // to 0.01°
    std::string locator;            // 6 characters
    std::string markLayer, markId;  // the plugin's own mark there, with an id
    std::string station;            // a station's dot there
    bool shift = false, ctrl = false, alt = false;
};

// The spot for a point of the earth, rounded as a plugin hears it.
GlobusSpot spotAt(const globus::LatLon& at);

// What a hover says, to tell one from the last: the square, the mark and
// the station (or "off").
std::string hoverKey(const GlobusSpot& spot);

// The globe's hovers for one plugin: sent only when what is under the
// pointer changes, at most one in HOVER_GAP_MS, the latest kept while it
// waits, so where the pointer stopped is always sent.
class HoverGate
{
public:
    // The pointer is at spot: the spot to send now, if any.
    std::optional<GlobusSpot> offer(const GlobusSpot& spot, uint64_t nowMs);
    // A spot that waited out the gap, to send now.
    std::optional<GlobusSpot> due(uint64_t nowMs);
    // Forget what was sent: the next hover goes whatever it is.
    void reset();

private:
    std::string sentKey_;
    bool sentAny_ = false;
    uint64_t sentMs_ = 0;
    std::optional<GlobusSpot> waiting_;
};

} // namespace ragtime::plugin

#endif
