#include "ragtime/plugin/Globus.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

namespace ragtime::plugin
{

namespace
{

constexpr double PI = 3.14159265358979323846;
constexpr double RADIANS = PI / 180.0;
constexpr double EARTH_RADIUS_KM = 6371.0088;
// Great circles and a square's parallels are drawn in steps of at most
// this many degrees; a ring in this many steps.
constexpr double STEP_DEGREES = 2.0;
constexpr int RING_STEPS = 120;

using globus::LatLon;
using globus::Outline;
using globus::Point;
using globus::Vec3;

Vec3 cross(const Vec3& a, const Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

double length(const Vec3& a)
{
    return std::sqrt(globus::dot(a, a));
}

Vec3 normalized(const Vec3& a)
{
    double l = length(a);
    return l > 0.0 ? Vec3{a.x / l, a.y / l, a.z / l} : a;
}

double angleOf(const Vec3& a, const Vec3& b)
{
    return std::atan2(length(cross(a, b)), globus::dot(a, b));
}

bool plainText(const std::string& s)
{
    for (char c : s)
    {
        unsigned char u = (unsigned char)c;
        if (u < 0x20 || u == 0x7F) return false;
    }
    return true;
}

size_t characters(const std::string& s)
{
    size_t n = 0;
    for (char c : s)
    {
        if (((unsigned char)c & 0xC0) != 0x80) n++;
    }
    return n;
}

bool validId(const std::string& id)
{
    if (id.empty() || id.size() > MAX_GLOBUS_ID) return false;
    for (char c : id)
    {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'
                  || c == '.' || c == ':';
        if (!ok) return false;
    }
    return true;
}

// An optional text field: absent is fine; else a string of plain text of
// at most max characters.
bool textField(const json::Value& v, const char* key, size_t max, std::string& out, std::string& why)
{
    const json::Value* f = v.member(key);
    if (f == nullptr) return true;
    if (!f->isString() || characters(f->string) > max || !plainText(f->string))
    {
        why = std::string(key) + " must be plain text of at most " + std::to_string(max) + " characters";
        return false;
    }
    out = f->string;
    return true;
}

std::string numberText(double v)
{
    std::string s = std::to_string(v);
    s.erase(s.find_last_not_of('0') + 1);
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

bool numberField(const json::Value& v, const char* key, double lo, double hi, double& out, std::string& why)
{
    const json::Value* f = v.member(key);
    if (f == nullptr) return true;
    if (!f->isNumber() || !std::isfinite(f->number) || f->number < lo || f->number > hi)
    {
        why = std::string(key) + " must be a number from " + numberText(lo) + " to " + numberText(hi);
        return false;
    }
    out = f->number;
    return true;
}

bool placeField(const json::Value& v, const char* key, LatLon& out, std::string& why)
{
    const json::Value* f = v.member(key);
    if (f == nullptr)
    {
        why = std::string("a ") + key + " is needed";
        return false;
    }
    if (!parseGlobusPlace(*f, out, why))
    {
        why = std::string(key) + ": " + why;
        return false;
    }
    return true;
}

bool placesField(const json::Value& v, size_t least, std::vector<LatLon>& out, std::string& why)
{
    const json::Value* f = v.member("points");
    if (f == nullptr || !f->isArray() || f->items.size() < least || f->items.size() > MAX_MARK_POINTS)
    {
        why = "points must be " + std::to_string(least) + " to " + std::to_string(MAX_MARK_POINTS) + " places";
        return false;
    }
    for (const json::Value& p : f->items)
    {
        LatLon at;
        if (!parseGlobusPlace(p, at, why))
        {
            why = "points: " + why;
            return false;
        }
        out.push_back(at);
    }
    return true;
}

// Great circles from each point to the next, in steps of at most
// STEP_DEGREES; closed, back to the first, leaving it off the end.
std::vector<Vec3> greatCircles(const std::vector<LatLon>& places, bool closed)
{
    std::vector<Vec3> shape;
    if (places.empty()) return shape;
    shape.push_back(globus::toVector(places.front()));
    size_t legs = closed ? places.size() : places.size() - 1;
    for (size_t i = 0; i < legs; i++)
    {
        Vec3 a = globus::toVector(places[i]);
        Vec3 b = globus::toVector(places[(i + 1) % places.size()]);
        int steps = std::max(1, (int)std::ceil(angleOf(a, b) / (STEP_DEGREES * RADIANS)));
        std::vector<Vec3> leg = globus::greatCircle(a, b, steps);
        shape.insert(shape.end(), leg.begin() + 1, leg.end());
    }
    if (closed && shape.size() > 1) shape.pop_back();
    return shape;
}

// A square's edges: along its meridians and its parallels (which are not
// great circles), in steps of at most STEP_DEGREES.
std::vector<Vec3> squareShape(const std::vector<LatLon>& corners)
{
    std::vector<Vec3> shape;
    for (size_t i = 0; i < corners.size(); i++)
    {
        const LatLon& a = corners[i];
        const LatLon& b = corners[(i + 1) % corners.size()];
        double span = std::max(std::fabs(b.lat - a.lat), std::fabs(b.lon - a.lon));
        int steps = std::max(1, (int)std::ceil(span / STEP_DEGREES));
        for (int k = 0; k < steps; k++)
        {
            double t = (double)k / steps;
            shape.push_back(globus::toVector(LatLon{a.lat + (b.lat - a.lat) * t, a.lon + (b.lon - a.lon) * t}));
        }
    }
    return shape;
}

// Every point km from at, anticlockwise seen from outside.
std::vector<Vec3> ringShape(const LatLon& at, double km)
{
    Vec3 c = globus::toVector(at);
    Vec3 e1 = std::fabs(c.z) < 0.9 ? normalized(cross(Vec3{0.0, 0.0, 1.0}, c)) : normalized(cross(Vec3{1.0, 0.0, 0.0}, c));
    Vec3 e2 = cross(c, e1);
    double d = km / EARTH_RADIUS_KM;
    std::vector<Vec3> shape;
    for (int k = 0; k < RING_STEPS; k++)
    {
        double t = 2.0 * PI * k / RING_STEPS;
        double ct = std::cos(t), st = std::sin(t);
        shape.push_back(normalized(Vec3{c.x * std::cos(d) + (e1.x * ct + e2.x * st) * std::sin(d),
                                        c.y * std::cos(d) + (e1.y * ct + e2.y * st) * std::sin(d),
                                        c.z * std::cos(d) + (e1.z * ct + e2.z * st) * std::sin(d)}));
    }
    return shape;
}

double distanceToSegment(const Point& p, const Point& a, const Point& b)
{
    double dx = b.x - a.x, dy = b.y - a.y;
    double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0, 1.0) : 0.0;
    return std::hypot(p.x - (a.x + dx * t), p.y - (a.y + dy * t));
}

// The winding number of the outlines round p: inside by the non-zero rule
// when it isn't 0.
int windingAround(const std::vector<Outline>& outlines, const Point& p)
{
    int winding = 0;
    for (const Outline& o : outlines)
    {
        for (size_t i = 0; i < o.size(); i++)
        {
            const Point& a = o[i];
            const Point& b = o[(i + 1) % o.size()];
            double side = (b.x - a.x) * (p.y - a.y) - (p.x - a.x) * (b.y - a.y);
            if (a.y <= p.y)
            {
                if (b.y > p.y && side > 0.0) winding++;
            }
            else if (b.y <= p.y && side < 0.0)
            {
                winding--;
            }
        }
    }
    return winding;
}

double rounded(double v)
{
    double r = std::round(v * 100.0) / 100.0;
    return r == 0.0 ? 0.0 : r;   // no -0
}

} // namespace

const char* markKindName(GlobusMark::Kind kind)
{
    switch (kind)
    {
        case GlobusMark::Kind::Point: return "point";
        case GlobusMark::Kind::Path: return "path";
        case GlobusMark::Kind::Line: return "line";
        case GlobusMark::Kind::Area: return "area";
        case GlobusMark::Kind::Ring: return "ring";
        case GlobusMark::Kind::Square: return "square";
    }
    return "";
}

bool locatorBounds(const std::string& locator, LatLon& southWest, LatLon& northEast)
{
    size_t n = locator.size();
    if (n != 2 && n != 4 && n != 6) return false;
    auto upper = [](char c) { return (char)std::toupper((unsigned char)c); };
    char f0 = upper(locator[0]), f1 = upper(locator[1]);
    if (f0 < 'A' || f0 > 'R' || f1 < 'A' || f1 > 'R') return false;
    double lon = (f0 - 'A') * 20.0 - 180.0, lat = (f1 - 'A') * 10.0 - 90.0;
    double w = 20.0, h = 10.0;
    if (n >= 4)
    {
        char s0 = locator[2], s1 = locator[3];
        if (s0 < '0' || s0 > '9' || s1 < '0' || s1 > '9') return false;
        lon += (s0 - '0') * 2.0;
        lat += (s1 - '0') * 1.0;
        w = 2.0;
        h = 1.0;
    }
    if (n == 6)
    {
        char u0 = upper(locator[4]), u1 = upper(locator[5]);
        if (u0 < 'A' || u0 > 'X' || u1 < 'A' || u1 > 'X') return false;
        lon += (u0 - 'A') * (2.0 / 24.0);
        lat += (u1 - 'A') * (1.0 / 24.0);
        w = 2.0 / 24.0;
        h = 1.0 / 24.0;
    }
    southWest = {lat, lon};
    northEast = {lat + h, lon + w};
    return true;
}

bool parseGlobusPlace(const json::Value& v, LatLon& out, std::string& why)
{
    if (!v.isObject())
    {
        why = "a place must be an object";
        return false;
    }
    if (const std::string* locator = v.stringAt("locator"))
    {
        LatLon sw, ne;
        if (!locatorBounds(*locator, sw, ne))
        {
            why = "a locator must be 2, 4 or 6 characters of a Maidenhead square";
            return false;
        }
        out = {(sw.lat + ne.lat) / 2.0, (sw.lon + ne.lon) / 2.0};
        return true;
    }
    std::optional<double> lat = v.numberAt("lat");
    std::optional<double> lon = v.numberAt("lon");
    if (!lat || !lon || !std::isfinite(*lat) || !std::isfinite(*lon) || *lat < -90.0 || *lat > 90.0
        || *lon < -180.0 || *lon > 180.0)
    {
        why = "a place is a locator, or lat from -90 to 90 and lon from -180 to 180";
        return false;
    }
    out = {*lat, *lon};
    return true;
}

bool parseGlobusMark(const json::Value& v, GlobusMark& out, std::string& why)
{
    if (!v.isObject())
    {
        why = "a mark must be an object";
        return false;
    }
    GlobusMark m;
    const std::string* kind = v.stringAt("kind");
    if (kind == nullptr)
    {
        why = "a mark needs a kind";
        return false;
    }
    if (*kind == "point")
    {
        m.kind = GlobusMark::Kind::Point;
        LatLon at;
        if (!placeField(v, "at", at, why)) return false;
        m.places.push_back(at);
        if (!textField(v, "label", MAX_MARK_LABEL, m.label, why)) return false;
        if (!numberField(v, "size", MIN_MARK_SIZE, MAX_MARK_SIZE, m.size, why)) return false;
        m.shape.push_back(globus::toVector(at));
    }
    else if (*kind == "path")
    {
        m.kind = GlobusMark::Kind::Path;
        LatLon from, to;
        if (!placeField(v, "from", from, why) || !placeField(v, "to", to, why)) return false;
        m.places = {from, to};
        m.shape = greatCircles(m.places, false);
    }
    else if (*kind == "line" || *kind == "area")
    {
        bool area = *kind == "area";
        m.kind = area ? GlobusMark::Kind::Area : GlobusMark::Kind::Line;
        if (!placesField(v, area ? 3 : 2, m.places, why)) return false;
        m.shape = greatCircles(m.places, area);
    }
    else if (*kind == "ring")
    {
        m.kind = GlobusMark::Kind::Ring;
        LatLon at;
        if (!placeField(v, "at", at, why)) return false;
        const json::Value* km = v.member("km");
        if (km == nullptr)
        {
            why = "a ring needs km";
            return false;
        }
        m.km = 0.0;
        if (!numberField(v, "km", MIN_RING_KM, MAX_RING_KM, m.km, why)) return false;
        m.places.push_back(at);
        m.shape = ringShape(at, m.km);
    }
    else if (*kind == "square")
    {
        m.kind = GlobusMark::Kind::Square;
        const std::string* locator = v.stringAt("locator");
        LatLon sw, ne;
        if (locator == nullptr || !locatorBounds(*locator, sw, ne))
        {
            why = "a square needs a locator of 2, 4 or 6 characters";
            return false;
        }
        m.locator = *locator;
        for (size_t i = 0; i < m.locator.size(); i++)
        {
            char& c = m.locator[i];
            c = i < 2 ? (char)std::toupper((unsigned char)c) : (char)std::tolower((unsigned char)c);
        }
        // Clear of the poles, so its corners stay four points.
        double south = std::max(sw.lat, -89.99), north = std::min(ne.lat, 89.99);
        m.places = {{south, sw.lon}, {south, ne.lon}, {north, ne.lon}, {north, sw.lon}};
        m.shape = squareShape(m.places);
    }
    else
    {
        why = "kind must be point, path, line, area, ring or square";
        return false;
    }

    if (const json::Value* id = v.member("id"))
    {
        if (!id->isString() || id->string.empty() || characters(id->string) > MAX_GLOBUS_ID
            || !plainText(id->string))
        {
            why = "id must be plain text of at most 32 characters";
            return false;
        }
        m.id = id->string;
    }
    if (const json::Value* colour = v.member("colour"))
    {
        if (!parseColour(*colour, m.colour))
        {
            why = "colour must be \"#rrggbb\" or a theme colour (\"@highlight\")";
            return false;
        }
    }
    if (const json::Value* fill = v.member("fill"))
    {
        if (!m.closed())
        {
            why = "only an area, square or ring has a fill";
            return false;
        }
        if (!parseColour(*fill, m.fill))
        {
            why = "fill must be \"#rrggbb\" or a theme colour (\"@highlight\")";
            return false;
        }
    }
    if (!numberField(v, "width", MIN_MARK_WIDTH, MAX_MARK_WIDTH, m.width, why)) return false;
    if (const json::Value* dash = v.member("dash"))
    {
        if (!dash->isBool())
        {
            why = "dash must be true or false";
            return false;
        }
        m.dash = dash->boolean;
    }
    if (!textField(v, "tip", MAX_MARK_TIP, m.tip, why)) return false;
    out = std::move(m);
    return true;
}

bool parseGlobusLayer(const json::Value& params, GlobusLayer& out, std::string& why)
{
    GlobusLayer layer;
    const std::string* id = params.stringAt("layer");
    if (id == nullptr || !validId(*id))
    {
        why = "layer must be 1 to 32 letters, digits or -_.:";
        return false;
    }
    layer.id = *id;
    const std::string* title = params.stringAt("title");
    if (title == nullptr || title->empty() || characters(*title) > MAX_GLOBUS_TITLE || !plainText(*title))
    {
        why = "title must be plain text of 1 to 32 characters";
        return false;
    }
    layer.title = *title;
    if (const json::Value* visible = params.member("visible"))
    {
        if (!visible->isBool())
        {
            why = "visible must be true or false";
            return false;
        }
        layer.visible = visible->boolean;
    }
    if (const json::Value* clicks = params.member("clicks"))
    {
        if (!clicks->isBool())
        {
            why = "clicks must be true or false";
            return false;
        }
        layer.clicks = clicks->boolean;
    }
    const json::Value* marks = params.member("marks");
    if (const json::Value* paint = params.member("paint"))
    {
        // A painted layer: how often, where, and no marks.
        if (!paint->isObject())
        {
            why = "paint must be an object";
            return false;
        }
        layer.painted = true;
        if (const json::Value* fps = paint->member("fps"))
        {
            if (!fps->isNumber() || fps->number != std::floor(fps->number) || fps->number < MIN_PAINT_FPS ||
                fps->number > MAX_PAINT_FPS)
            {
                why = "paint's fps must be a whole number from 1 to 30";
                return false;
            }
            layer.fps = (int)fps->number;
        }
        if (const json::Value* above = paint->member("above"))
        {
            if (!above->isBool())
            {
                why = "paint's above must be true or false";
                return false;
            }
            layer.above = above->boolean;
        }
        if (marks != nullptr && (!marks->isArray() || !marks->items.empty()))
        {
            why = "a painted layer has no marks";
            return false;
        }
        out = std::move(layer);
        return true;
    }
    if (marks == nullptr || !marks->isArray())
    {
        why = "marks must be an array";
        return false;
    }
    if (marks->items.size() > MAX_GLOBUS_MARKS)
    {
        why = "more than 500 marks";
        return false;
    }
    for (size_t i = 0; i < marks->items.size(); i++)
    {
        GlobusMark mark;
        if (!parseGlobusMark(marks->items[i], mark, why))
        {
            why = "mark " + std::to_string(i) + ": " + why;
            return false;
        }
        layer.marks.push_back(std::move(mark));
    }
    if (layer.places() > MAX_GLOBUS_PLACES)
    {
        why = "more than 2,000 places";
        return false;
    }
    out = std::move(layer);
    return true;
}

size_t GlobusLayer::places() const
{
    size_t n = 0;
    for (const GlobusMark& m : marks) n += m.placeCount();
    return n;
}

bool GlobusLayers::set(GlobusLayer layer, std::string& why)
{
    size_t marks = layer.marks.size();
    size_t places = layer.places();
    bool known = false;
    for (const GlobusLayer& l : layers_)
    {
        if (l.id == layer.id)
        {
            known = true;
            continue;
        }
        marks += l.marks.size();
        places += l.places();
    }
    if (!known && layers_.size() >= MAX_GLOBUS_LAYERS)
    {
        why = "a plugin may have 4 layers";
        return false;
    }
    if (marks > MAX_GLOBUS_MARKS)
    {
        why = "more than 500 marks in the plugin's layers";
        return false;
    }
    if (places > MAX_GLOBUS_PLACES)
    {
        why = "more than 2,000 places in the plugin's layers";
        return false;
    }
    for (GlobusLayer& l : layers_)
    {
        if (l.id == layer.id)
        {
            l = std::move(layer);
            return true;
        }
    }
    layers_.push_back(std::move(layer));
    return true;
}

bool GlobusLayers::remove(const std::string& id)
{
    auto it = std::find_if(layers_.begin(), layers_.end(), [&](const GlobusLayer& l) { return l.id == id; });
    if (it == layers_.end()) return false;
    layers_.erase(it);
    return true;
}

const GlobusLayer* GlobusLayers::find(const std::string& id) const
{
    for (const GlobusLayer& l : layers_)
        if (l.id == id) return &l;
    return nullptr;
}

bool GlobusLayers::wantsClicks() const
{
    for (const GlobusLayer& l : layers_)
        if (l.clicks) return true;
    return false;
}

MarkOnScreen markOnScreen(const GlobusMark& mark, const globus::View& view, const globus::Window& window)
{
    MarkOnScreen drawn;
    if (mark.shape.empty()) return drawn;
    if (mark.kind == GlobusMark::Kind::Point)
    {
        if (globus::toView(view.attitude, mark.shape.front()).z > 0.0)
            drawn.dot = globus::onScreen(view, window, mark.shape.front());
        return drawn;
    }
    if (!mark.closed())
    {
        drawn.lines = globus::nearRuns(mark.shape, view, window);
        return drawn;
    }
    std::vector<Vec3> round = mark.shape;
    round.push_back(mark.shape.front());
    drawn.lines = globus::nearRuns(round, view, window);
    // A ring wider than half the earth would bound the far side round its
    // own middle: it is drawn without its inside.
    if (!(mark.kind == GlobusMark::Kind::Ring && mark.km > PI * EARTH_RADIUS_KM / 2.0))
        drawn.fills = globus::areaOutlines(mark.shape, view, window);
    return drawn;
}

bool markHit(const GlobusMark& mark, const MarkOnScreen& drawn, const Point& p)
{
    if (drawn.dot)
        return std::hypot(p.x - drawn.dot->x, p.y - drawn.dot->y) <= mark.size / 2.0 + HIT_SLOP_PX;
    double reach = mark.width / 2.0 + HIT_SLOP_PX;
    for (const Outline& line : drawn.lines)
    {
        for (size_t i = 1; i < line.size(); i++)
            if (distanceToSegment(p, line[i - 1], line[i]) <= reach) return true;
    }
    return !drawn.fills.empty() && windingAround(drawn.fills, p) != 0;
}

GlobusSpot spotAt(const LatLon& at)
{
    GlobusSpot spot;
    spot.off = false;
    spot.lat = rounded(at.lat);
    spot.lon = rounded(at.lon);
    spot.locator = globus::locatorOf(at);
    return spot;
}

std::string hoverKey(const GlobusSpot& spot)
{
    if (spot.off) return "off";
    return spot.locator + "\x1f" + spot.markLayer + "\x1f" + spot.markId + "\x1f" + spot.station;
}

std::optional<GlobusSpot> HoverGate::offer(const GlobusSpot& spot, uint64_t nowMs)
{
    std::string key = hoverKey(spot);
    if (sentAny_ && key == sentKey_)
    {
        // Back where it was last sent: whatever waited is old news.
        waiting_.reset();
        return std::nullopt;
    }
    if (!sentAny_ && spot.off && !waiting_)
    {
        // Never over the globe yet: nothing to say it left.
        return std::nullopt;
    }
    if (sentAny_ && nowMs < sentMs_ + HOVER_GAP_MS)
    {
        waiting_ = spot;
        return std::nullopt;
    }
    waiting_.reset();
    sentAny_ = true;
    sentKey_ = key;
    sentMs_ = nowMs;
    return spot;
}

std::optional<GlobusSpot> HoverGate::due(uint64_t nowMs)
{
    if (!waiting_ || nowMs < sentMs_ + HOVER_GAP_MS) return std::nullopt;
    GlobusSpot spot = *waiting_;
    waiting_.reset();
    sentAny_ = true;
    sentKey_ = hoverKey(spot);
    sentMs_ = nowMs;
    return spot;
}

void HoverGate::reset()
{
    sentKey_.clear();
    sentAny_ = false;
    sentMs_ = 0;
    waiting_.reset();
}

namespace
{

json::Value vectorValue(const globus::Vec3& v)
{
    json::Value a = json::Value::array();
    a.push(json::Value::of(v.x));
    a.push(json::Value::of(v.y));
    a.push(json::Value::of(v.z));
    return a;
}

} // namespace

json::Value globusFrameValue(const std::string& layer, const GlobusFrame& frame)
{
    json::Value v = json::Value::object();
    v.set("layer", json::Value::of(layer));
    v.set("width", json::Value::of(frame.width));
    v.set("height", json::Value::of(frame.height));
    v.set("scale", json::Value::of(frame.scale));
    v.set("radius", json::Value::of(frame.view.radius));
    v.set("right", vectorValue(frame.view.attitude.right));
    v.set("up", vectorValue(frame.view.attitude.up));
    v.set("out", vectorValue(frame.view.attitude.out));
    json::Value sun = json::Value::object();
    sun.set("lat", json::Value::of(frame.sun.lat));
    sun.set("lon", json::Value::of(frame.sun.lon));
    v.set("sun", sun);
    if (frame.pointerIn)
    {
        json::Value pointer = json::Value::object();
        pointer.set("x", json::Value::of(frame.x));
        pointer.set("y", json::Value::of(frame.y));
        v.set("pointer", pointer);
    }
    v.set("held", json::Value::of(frame.held));
    v.set("ms", json::Value::of(frame.ms));
    return v;
}

} // namespace ragtime::plugin
