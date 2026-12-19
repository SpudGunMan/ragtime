// Plugins on Globus (docs/PLUGINS.md, "Globus"): layers read and checked
// with their limits, the marks' shapes on the earth and on the screen, which
// mark the pointer is on, the hover gate, and the link's globus.* methods,
// globus.clicked, globus.hover and the globe's menu.invoked, and painted
// layers' frames (globus.paint), played against a pretend plugin.
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/globus/Globe.h"
#include "ragtime/json/Json.h"
#include "ragtime/plugin/Globus.h"
#include "ragtime/plugin/Link.h"
#include "ragtime/plugin/Menu.h"

using namespace ragtime;
using namespace ragtime::plugin;
using globus::LatLon;

namespace
{

const uint64_t T0 = 1792627200000; // 2026-10-22 00:00 UTC

json::Value parsed(const std::string& text)
{
    json::Value v;
    std::string error;
    CHECK(json::parse(text, v, &error));
    return v;
}

struct Plugin
{
    std::vector<json::Value> got;
    int changes = 0;

    Link::Callbacks callbacks()
    {
        Link::Callbacks cb;
        cb.write = [this](const std::string& line) {
            json::Value v;
            CHECK(json::parse(line.substr(0, line.size() - 1), v, nullptr));
            got.push_back(v);
        };
        cb.requestCall = [](const std::string&, const std::string&) { return std::string(); };
        cb.chatNote = [](const std::string&, const std::string&, const std::string&) {};
        cb.menuChanged = []() {};
        cb.globusChanged = [this]() { changes++; };
        return cb;
    }

    std::vector<const json::Value*> all(const std::string& name) const
    {
        std::vector<const json::Value*> out;
        for (const json::Value& v : got)
        {
            const std::string* m = v.stringAt("method");
            if (m != nullptr && *m == name) out.push_back(v.objectAt("params"));
        }
        return out;
    }

    const json::Value* answer(double id) const
    {
        for (const json::Value& v : got)
        {
            if (v.member("method") == nullptr && v.numberAt("id") && *v.numberAt("id") == id)
                return v.objectAt("result");
        }
        return nullptr;
    }

    // The error code request id was refused with, or 0.
    int refused(double id) const
    {
        for (const json::Value& v : got)
        {
            if (v.member("method") == nullptr && v.numberAt("id") && *v.numberAt("id") == id)
            {
                const json::Value* e = v.objectAt("error");
                return e != nullptr && e->numberAt("code") ? (int)*e->numberAt("code") : 0;
            }
        }
        return 0;
    }
};

Manifest manifest()
{
    Manifest m;
    m.id = "map";
    m.name = "Map";
    m.version = "1.0";
    m.app = 0xF001;
    m.run = {"true"};
    return m;
}

void start(Link& link, uint64_t nowMs)
{
    link.setStation({"AG7EW", "CN85pm"});
    Conditions c;
    c.callsign = "AG7EW";
    c.hostUp = true;
    link.setConditions(c, "", nowMs);
    link.onLine(R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"api":1,"app":61441}})", nowMs);
}

void request(Link& link, int id, const std::string& method, const std::string& params, uint64_t nowMs)
{
    link.onLine("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",\"method\":\"" + method
                    + "\",\"params\":" + params + "}",
                nowMs);
}

// A window looking straight down on a place, north up.
globus::View lookingDown(const LatLon& at, double radius = 148.0)
{
    globus::View view;
    view.attitude = globus::lookingAt(globus::toVector(at));
    view.radius = radius;
    return view;
}

//-------------------------------------------------------------------------

void testPlaces()
{
    LatLon at;
    std::string why;
    CHECK(parseGlobusPlace(parsed(R"({"lat":45.5,"lon":-122.6})"), at, why));
    CHECK(at.lat == 45.5 && at.lon == -122.6);
    // A locator is the middle of its square, field, square or subsquare.
    CHECK(parseGlobusPlace(parsed(R"({"locator":"CN85pm"})"), at, why));
    CHECK(std::fabs(at.lat - (45.0 + 12.5 / 24.0)) < 1e-9 && std::fabs(at.lon - (-124.0 + 31.0 / 24.0)) < 1e-9);
    CHECK(parseGlobusPlace(parsed(R"({"locator":"cn85"})"), at, why));
    CHECK(std::fabs(at.lat - 45.5) < 1e-9 && std::fabs(at.lon - (-123.0)) < 1e-9);
    CHECK(parseGlobusPlace(parsed(R"({"locator":"CN"})"), at, why));
    CHECK(std::fabs(at.lat - 45.0) < 1e-9 && std::fabs(at.lon - (-130.0)) < 1e-9);
    CHECK(!parseGlobusPlace(parsed(R"({"locator":"CN8"})"), at, why));
    CHECK(!parseGlobusPlace(parsed(R"({"locator":"SS00"})"), at, why));
    CHECK(!parseGlobusPlace(parsed(R"({"locator":"CN85zz"})"), at, why));
    CHECK(!parseGlobusPlace(parsed(R"({"lat":91,"lon":0})"), at, why));
    CHECK(!parseGlobusPlace(parsed(R"({"lat":0,"lon":-180.5})"), at, why));
    CHECK(!parseGlobusPlace(parsed(R"({"lat":0})"), at, why));
    CHECK(!parseGlobusPlace(parsed(R"("CN85")"), at, why));

    LatLon sw, ne;
    CHECK(locatorBounds("JJ00aa", sw, ne));
    CHECK(sw.lat == 0.0 && sw.lon == 0.0 && std::fabs(ne.lat - 1.0 / 24.0) < 1e-12 && std::fabs(ne.lon - 1.0 / 12.0) < 1e-12);
    CHECK(locatorBounds("AA", sw, ne) && sw.lat == -90.0 && sw.lon == -180.0 && ne.lat == -80.0 && ne.lon == -160.0);
}

void testMarks()
{
    GlobusMark m;
    std::string why;
    CHECK(parseGlobusMark(parsed(R"({"kind":"point","at":{"locator":"CN85"},"label":"Home","size":8,"id":"h"})"), m, why));
    CHECK(m.kind == GlobusMark::Kind::Point && m.label == "Home" && m.size == 8.0 && m.id == "h");
    CHECK(m.shape.size() == 1);
    // Default colour is the theme's highlight.
    CHECK(m.colour.theme == ThemeColour::Highlight && m.fill.none && m.width == DEFAULT_MARK_WIDTH);

    // A path's great circle in steps of at most 2°: Portland to London is
    // about 70° of arc.
    CHECK(parseGlobusMark(parsed(R"({"kind":"path","from":{"lat":45.5,"lon":-122.7},"to":{"lat":51.5,"lon":-0.1}})"), m, why));
    CHECK(m.shape.size() >= 36 && m.shape.size() <= 40);
    double km = globus::distanceKm({45.5, -122.7}, {51.5, -0.1});
    CHECK(km > 7800.0 && km < 7950.0);
    // Its middle is on the great circle, far north of either end.
    LatLon mid = globus::toLatLon(m.shape[m.shape.size() / 2]);
    CHECK(mid.lat > 60.0);

    CHECK(parseGlobusMark(parsed(R"({"kind":"line","points":[{"lat":0,"lon":0},{"lat":0,"lon":10},{"lat":10,"lon":10}],"dash":true,"width":3})"), m, why));
    CHECK(m.places.size() == 3 && m.dash && m.width == 3.0);
    CHECK(m.shape.size() == 11);   // 5 steps of 2° each way, both ends in
    CHECK(!parseGlobusMark(parsed(R"({"kind":"line","points":[{"lat":0,"lon":0}]})"), m, why));

    CHECK(parseGlobusMark(parsed(R"({"kind":"area","points":[{"lat":0,"lon":0},{"lat":0,"lon":4},{"lat":4,"lon":4}],"fill":"#ff000080"})"), m, why));
    CHECK(m.closed() && !m.fill.none && m.fill.r == 255 && m.fill.a == 0x80);
    CHECK(m.shape.size() == 2 + 2 + 3);   // closed, the first not repeated
    CHECK(!parseGlobusMark(parsed(R"({"kind":"area","points":[{"lat":0,"lon":0},{"lat":0,"lon":4}]})"), m, why));

    // A ring: every point km from its middle.
    CHECK(parseGlobusMark(parsed(R"({"kind":"ring","at":{"lat":45,"lon":-122},"km":1000,"colour":"@text"})"), m, why));
    CHECK(m.colour.theme == ThemeColour::Text);
    bool even = true;
    for (const globus::Vec3& p : m.shape)
        even = even && std::fabs(globus::distanceKm({45.0, -122.0}, globus::toLatLon(p)) - 1000.0) < 0.5;
    CHECK(even);
    CHECK(!parseGlobusMark(parsed(R"({"kind":"ring","at":{"lat":45,"lon":-122}})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"ring","at":{"lat":45,"lon":-122},"km":0.5})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"ring","at":{"lat":45,"lon":-122},"km":20001})"), m, why));

    // A square counts as one place; its corners are its bounds.
    CHECK(parseGlobusMark(parsed(R"({"kind":"square","locator":"cn85PM","fill":"@highlight"})"), m, why));
    CHECK(m.locator == "CN85pm" && m.placeCount() == 1 && m.places.size() == 4);
    CHECK(m.places[0].lat == 45.0 + 12.0 / 24.0 && m.places[0].lon == -124.0 + 15.0 / 12.0);
    CHECK(parseGlobusMark(parsed(R"({"kind":"square","locator":"CN"})"), m, why));
    CHECK(m.shape.size() == 2 * (5 + 10));    // 10° tall in 5 steps, 20° wide in 10

    // What isn't right.
    CHECK(!parseGlobusMark(parsed(R"({"kind":"blob"})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"at":{"lat":0,"lon":0}})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":0,"lon":0},"size":20})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":0,"lon":0},"fill":"#fff"})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":0,"lon":0},"colour":"red"})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":0,"lon":0},"width":0.5})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":0,"lon":0},"label":"123456789012345678901234567890123"})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":0,"lon":0},"tip":"a\nb"})"), m, why));
    CHECK(!parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":0,"lon":0},"dash":1})"), m, why));
    CHECK(why.find("dash") != std::string::npos);
}

void testLayers()
{
    GlobusLayer layer;
    std::string why;
    CHECK(parseGlobusLayer(parsed(R"({"layer":"games","title":"Games","marks":[{"kind":"point","at":{"locator":"FN31"}}],"clicks":true})"), layer, why));
    CHECK(layer.id == "games" && layer.title == "Games" && layer.visible && layer.clicks && layer.marks.size() == 1);
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"a b","title":"x","marks":[]})"), layer, why));
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"a","marks":[]})"), layer, why));
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"a","title":"x"})"), layer, why));
    // Which mark is wrong, by its place in the list.
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"a","title":"x","marks":[{"kind":"point","at":{"lat":0,"lon":0}},{"kind":"nope"}]})"), layer, why));
    CHECK(why.find("mark 1") == 0);

    auto withPoints = [](const std::string& id, int n) {
        std::string marks;
        for (int i = 0; i < n; i++)
            marks += std::string(i ? "," : "") + "{\"kind\":\"point\",\"at\":{\"lat\":" + std::to_string(i % 80)
                     + ",\"lon\":0}}";
        GlobusLayer l;
        std::string w;
        CHECK(parseGlobusLayer(parsed("{\"layer\":\"" + id + "\",\"title\":\"t\",\"marks\":[" + marks + "]}"), l, w));
        return l;
    };
    GlobusLayers layers;
    CHECK(layers.set(withPoints("a", 200), why));
    CHECK(layers.set(withPoints("b", 200), why));
    // 600 marks would be too many: refused, and nothing changes.
    CHECK(!layers.set(withPoints("c", 200), why));
    CHECK(layers.all().size() == 2 && layers.find("c") == nullptr);
    // Drawn again in place, the old marks don't count.
    CHECK(layers.set(withPoints("a", 300), why));
    CHECK(layers.find("a")->marks.size() == 300 && layers.all().front().id == "a");
    CHECK(layers.set(withPoints("c", 0), why) && layers.set(withPoints("d", 0), why));
    CHECK(!layers.set(withPoints("e", 0), why));    // a fifth layer
    CHECK(why.find("4 layers") != std::string::npos);
    CHECK(layers.remove("d") && !layers.remove("d"));
    CHECK(layers.set(withPoints("e", 0), why));
    CHECK(!layers.wantsClicks());

    // 2,000 places: 40 areas of 60 points is 2,400.
    std::string areas;
    for (int i = 0; i < 40; i++)
    {
        std::string pts;
        for (int k = 0; k < 60; k++)
            pts += std::string(k ? "," : "") + "{\"lat\":" + std::to_string(std::sin(k * 0.1047) * 5) + ",\"lon\":"
                   + std::to_string(std::cos(k * 0.1047) * 5) + "}";
        areas += std::string(i ? "," : "") + "{\"kind\":\"area\",\"points\":[" + pts + "]}";
    }
    CHECK(!parseGlobusLayer(parsed("{\"layer\":\"z\",\"title\":\"t\",\"marks\":[" + areas + "]}"), layer, why));
    CHECK(why.find("2,000") != std::string::npos);
}

void testOnScreen()
{
    globus::Window window;   // 320 by 320
    const LatLon home{45.5, -122.6};
    globus::View view = lookingDown(home);
    GlobusMark m;
    std::string why;

    // A point in the middle of the view is in the middle of the window.
    CHECK(parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":45.5,"lon":-122.6},"size":6})"), m, why));
    MarkOnScreen drawn = markOnScreen(m, view, window);
    CHECK(drawn.dot && std::fabs(drawn.dot->x - 160.0) < 1e-6 && std::fabs(drawn.dot->y - 160.0) < 1e-6);
    CHECK(markHit(m, drawn, {160.0 + 5.9, 160.0}));
    CHECK(!markHit(m, drawn, {160.0 + 6.1, 160.0}));
    // On the far side, nothing shows.
    CHECK(parseGlobusMark(parsed(R"({"kind":"point","at":{"lat":-45.5,"lon":57.4}})"), m, why));
    drawn = markOnScreen(m, view, window);
    CHECK(!drawn.dot && !markHit(m, drawn, {160.0, 160.0}));

    // A path from here halfway round the world goes behind: its near run
    // ends on the rim.
    CHECK(parseGlobusMark(parsed(R"({"kind":"path","from":{"lat":45.5,"lon":-122.6},"to":{"lat":0,"lon":40}})"), m, why));
    drawn = markOnScreen(m, view, window);
    CHECK(drawn.lines.size() == 1 && drawn.fills.empty());
    if (drawn.lines.size() == 1)
    {
        const globus::Point& end = drawn.lines[0].back();
        CHECK(std::fabs(std::hypot(end.x - 160.0, end.y - 160.0) - 148.0) < 0.5);
        CHECK(markHit(m, drawn, drawn.lines[0][3]));
    }

    // A ring round the middle: inside it is on it, as is its edge; well
    // outside is not.
    CHECK(parseGlobusMark(parsed(R"({"kind":"ring","at":{"lat":45.5,"lon":-122.6},"km":1000})"), m, why));
    drawn = markOnScreen(m, view, window);
    CHECK(drawn.fills.size() == 1 && drawn.lines.size() == 1);
    CHECK(markHit(m, drawn, {160.0, 160.0}));
    double r = 148.0 * std::sin(1000.0 / 6371.0088);
    CHECK(markHit(m, drawn, {160.0 + r + 1.0, 160.0}));
    CHECK(!markHit(m, drawn, {160.0 + r + 10.0, 160.0}));
    // A ring wider than half the world has no inside to fill.
    CHECK(parseGlobusMark(parsed(R"({"kind":"ring","at":{"lat":45.5,"lon":-122.6},"km":15000})"), m, why));
    drawn = markOnScreen(m, view, window);
    CHECK(drawn.fills.empty());

    // An area that goes round the back follows the rim: its outline
    // reaches the rim, and the whole near side of it is inside.
    CHECK(parseGlobusMark(parsed(R"({"kind":"area","points":[{"lat":-10,"lon":-140},{"lat":-10,"lon":20},{"lat":80,"lon":-60}]})"), m, why));
    drawn = markOnScreen(m, globus::View{globus::lookingAt(globus::toVector({20.0, -60.0})), 148.0}, window);
    CHECK(!drawn.fills.empty());
    CHECK(markHit(m, drawn, {160.0, 160.0}));
    CHECK(!markHit(m, drawn, {160.0, 300.0}));    // 60° S of the middle, south of the area

    // A square is inside its bounds.
    CHECK(parseGlobusMark(parsed(R"({"kind":"square","locator":"CN85"})"), m, why));
    drawn = markOnScreen(m, view, window);
    CHECK(markHit(m, drawn, {160.0, 160.0}));
    CHECK(!markHit(m, drawn, {160.0, 140.0}));
}

void testSpotsAndHover()
{
    GlobusSpot spot = spotAt({45.5123, -122.6789});
    CHECK(!spot.off && spot.lat == 45.51 && spot.lon == -122.68 && spot.locator == "CN85pm");
    CHECK(spotAt({-0.001, 0.0}).lat == 0.0 && !std::signbit(spotAt({-0.001, 0.0}).lat));

    HoverGate gate;
    GlobusSpot off;
    // Never over the globe: going off is nothing.
    CHECK(!gate.offer(off, T0));
    // The first goes at once; the same again is nothing.
    CHECK(gate.offer(spot, T0).has_value() && !gate.offer(spot, T0 + 500));
    // A new square within the gap waits, the latest kept.
    GlobusSpot a = spotAt({45.6, -122.6}), b = spotAt({45.7, -122.6});
    CHECK(gate.offer(a, T0 + 550).has_value());
    CHECK(!gate.offer(b, T0 + 600));
    CHECK(!gate.due(T0 + 640));
    GlobusSpot c = spotAt({45.8, -122.6});
    CHECK(!gate.offer(c, T0 + 645));
    std::optional<GlobusSpot> later = gate.due(T0 + 650);
    CHECK(later && later->locator == c.locator);
    CHECK(!gate.due(T0 + 800));
    // Back where it was sent within the gap: what waited is dropped.
    CHECK(!gate.offer(a, T0 + 700));
    CHECK(!gate.offer(c, T0 + 710));
    CHECK(!gate.due(T0 + 900));
    // A mark under the pointer is a change in the same square.
    GlobusSpot onMark = c;
    onMark.markLayer = "games";
    onMark.markId = "w1aw";
    CHECK(gate.offer(onMark, T0 + 1000).has_value());
    GlobusSpot gone;
    CHECK(gate.offer(gone, T0 + 1200).has_value() && gate.offer(gone, T0 + 1400) == std::nullopt);
    gate.reset();
    CHECK(!gate.offer(gone, T0 + 1500));
}

void testLink()
{
    uint64_t now = T0;
    Plugin p;
    Link link(manifest(), p.callbacks());
    start(link, now);
    const json::Value* hello = p.answer(1);
    CHECK(hello != nullptr && hello->boolAt("globus") && *hello->boolAt("globus"));

    request(link, 2, "globus.layer",
            R"({"layer":"games","title":"Games","marks":[{"kind":"point","at":{"locator":"FN31pr"},"id":"w1aw","tip":"W1AW wants chess"}]})",
            now);
    CHECK(p.answer(2) != nullptr && p.changes == 1);
    CHECK(link.globusLayers().all().size() == 1 && link.globusLayers().all()[0].marks[0].tip == "W1AW wants chess");
    // A bad one is refused, saying which, and the layers stay.
    request(link, 3, "globus.layer", R"({"layer":"games","title":"Games","marks":[{"kind":"ring","at":{"lat":0,"lon":0}}]})", now);
    CHECK(p.refused(3) == -32602 && p.changes == 1);
    CHECK(link.globusLayers().all()[0].marks.size() == 1);

    // Not listening: a click and a hover go nowhere.
    GlobusSpot spot = spotAt({41.7, -72.7});
    spot.markLayer = "games";
    spot.markId = "w1aw";
    spot.station = "W1AW";
    spot.shift = true;
    CHECK(!link.hearsGlobusClicks() && !link.hearsGlobusHover());
    link.globusClicked(spot, now);
    link.globusHovered(spot, now);
    CHECK(p.all("globus.clicked").empty() && p.all("globus.hover").empty());

    // Listening for clicks.
    request(link, 4, "globus.listen", R"({"on":true})", now);
    CHECK(p.answer(4) != nullptr && link.hearsGlobusClicks() && !link.hearsGlobusHover());
    link.globusClicked(spot, now);
    CHECK(p.all("globus.clicked").size() == 1);
    if (p.all("globus.clicked").size() == 1)
    {
        const json::Value* c = p.all("globus.clicked")[0];
        CHECK(*c->numberAt("lat") == 41.7 && *c->numberAt("lon") == -72.7 && *c->stringAt("locator") == "FN31pq");
        CHECK(*c->boolAt("shift") && !*c->boolAt("ctrl") && !*c->boolAt("alt"));
        CHECK(*c->stringAt("station") == "W1AW");
        const json::Value* mark = c->objectAt("mark");
        CHECK(mark != nullptr && *mark->stringAt("layer") == "games" && *mark->stringAt("id") == "w1aw");
    }
    // Hover, and the gap between hovers.
    request(link, 5, "globus.listen", R"({"on":false,"hover":true})", now);
    CHECK(!link.hearsGlobusClicks() && link.hearsGlobusHover());
    link.globusHovered(spot, now);
    GlobusSpot next = spotAt({42.0, -72.7});
    link.globusHovered(next, now + 50);
    CHECK(p.all("globus.hover").size() == 1);
    link.tick(now + 60);
    CHECK(p.all("globus.hover").size() == 1);
    link.tick(now + 100);
    CHECK(p.all("globus.hover").size() == 2);
    link.globusHovered(GlobusSpot(), now + 300);
    std::vector<const json::Value*> hovers = p.all("globus.hover");
    CHECK(hovers.size() == 3);
    if (hovers.size() == 3)
    {
        CHECK(*hovers[0]->stringAt("station") == "W1AW" && hovers[0]->member("shift") == nullptr);
        CHECK(*hovers[1]->stringAt("locator") == next.locator && hovers[1]->member("mark") == nullptr);
        CHECK(*hovers[2]->boolAt("off") && hovers[2]->member("lat") == nullptr);
    }
    request(link, 6, "globus.listen", R"({"hover":true})", now);
    CHECK(p.refused(6) == -32602);

    // A layer with clicks: true listens too.
    request(link, 7, "globus.layer", R"({"layer":"b","title":"B","marks":[],"clicks":true})", now);
    CHECK(link.hearsGlobusClicks());
    request(link, 8, "globus.remove", R"({"layer":"b"})", now);
    CHECK(p.answer(8) != nullptr && !link.hearsGlobusClicks() && link.globusLayers().all().size() == 1);

    // The globe's menu: needs "station" is the globe's alone.
    request(link, 9, "menu.set_globus", R"({"items":[{"id":"here","label":"Game here"},{"id":"dm","label":"Challenge","needs":"station"}]})", now);
    CHECK(p.answer(9) != nullptr && link.globusMenu().size() == 2);
    CHECK(link.globusMenu()[1].needs == MenuItem::Needs::Station);
    request(link, 10, "menu.set", R"({"items":[{"id":"x","label":"X","needs":"station"}]})", now);
    CHECK(p.refused(10) == -32602);
    link.globusMenuInvoked("dm", spot, now);
    std::vector<const json::Value*> invoked = p.all("menu.invoked");
    CHECK(invoked.size() == 1);
    if (invoked.size() == 1)
    {
        CHECK(*invoked[0]->stringAt("from") == "globus" && *invoked[0]->stringAt("item") == "dm");
        CHECK(*invoked[0]->stringAt("call") == "W1AW" && *invoked[0]->stringAt("locator") == "FN31pq");
        CHECK(invoked[0]->objectAt("mark") != nullptr);
    }
    request(link, 11, "menu.set_globus", R"({"items":[]})", now);
    CHECK(link.globusMenu().empty());
    request(link, 12, "globus.spin", R"({})", now);
    CHECK(p.refused(12) == -32601);
}

// The id of the last request Ragtime made of the plugin with this method.
double lastRequest(const Plugin& p, const std::string& method)
{
    double id = -1;
    for (const json::Value& v : p.got)
    {
        const std::string* m = v.stringAt("method");
        if (m != nullptr && *m == method && v.numberAt("id")) id = *v.numberAt("id");
    }
    return id;
}

void testPaintedLayers()
{
    // Read: a paint object, no marks, fps 1 to 30.
    GlobusLayer layer;
    std::string why;
    CHECK(parseGlobusLayer(parsed(R"({"layer":"snow","title":"Snow","paint":{"fps":25,"above":true}})"), layer, why));
    CHECK(layer.painted && layer.fps == 25 && layer.above && layer.marks.empty());
    CHECK(parseGlobusLayer(parsed(R"({"layer":"lights","title":"Lights","paint":{},"marks":[]})"), layer, why));
    CHECK(layer.painted && layer.fps == DEFAULT_PAINT_FPS && !layer.above);
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"x","title":"X","paint":{"fps":31}})"), layer, why));
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"x","title":"X","paint":{"fps":2.5}})"), layer, why));
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"x","title":"X","paint":{"above":1}})"), layer, why));
    CHECK(!parseGlobusLayer(parsed(R"({"layer":"x","title":"X","paint":true})"), layer, why));
    CHECK(!parseGlobusLayer(
        parsed(R"({"layer":"x","title":"X","paint":{},"marks":[{"kind":"point","at":{"locator":"FN31"}}]})"), layer,
        why));
    CHECK(why == "a painted layer has no marks");

    uint64_t now = T0;
    Plugin p;
    std::vector<std::pair<std::string, size_t>> painted;    // layer, ops
    Link::Callbacks cb = p.callbacks();
    cb.globusPainted = [&](const std::string& l, std::vector<PaintOp> ops) { painted.push_back({l, ops.size()}); };
    Link link(manifest(), cb);
    start(link, now);
    const json::Value* hello = p.answer(1);
    CHECK(hello != nullptr && hello->boolAt("globus_paint") && *hello->boolAt("globus_paint"));

    GlobusFrame frame;
    frame.width = 320;
    frame.height = 300;
    frame.view = lookingDown({45.0, -122.0}, 140.0);
    frame.sun = {-23.4, 10.0};
    frame.pointerIn = true;
    frame.x = 100;
    frame.y = 50;
    frame.ms = 12345;
    // No such layer, or one of marks: nothing is asked.
    CHECK(!link.paintGlobus("snow", frame, now));
    request(link, 2, "globus.layer", R"({"layer":"marks","title":"Marks","marks":[]})", now);
    CHECK(!link.paintGlobus("marks", frame, now));
    request(link, 3, "globus.layer", R"({"layer":"snow","title":"Snow","paint":{"fps":25,"above":true}})", now);
    CHECK(p.answer(3) != nullptr && link.globusLayers().all().size() == 2);

    CHECK(link.paintGlobus("snow", frame, now));
    std::vector<const json::Value*> asked = p.all("globus.paint");
    CHECK(asked.size() == 1);
    if (asked.size() == 1)
    {
        const json::Value* f = asked[0];
        CHECK(*f->stringAt("layer") == "snow" && *f->numberAt("width") == 320 && *f->numberAt("height") == 300);
        CHECK(*f->numberAt("radius") == 140 && *f->numberAt("ms") == 12345 && !*f->boolAt("held"));
        const json::Value* out = f->arrayAt("out");
        CHECK(out != nullptr && out->items.size() == 3);
        if (out != nullptr && out->items.size() == 3)
        {
            globus::Vec3 o = globus::toVector({45.0, -122.0});
            CHECK(std::fabs(out->items[0].number - o.x) < 1e-9 && std::fabs(out->items[2].number - o.z) < 1e-9);
        }
        CHECK(*f->objectAt("sun")->numberAt("lat") == -23.4);
        CHECK(*f->objectAt("pointer")->numberAt("x") == 100 && *f->objectAt("pointer")->numberAt("y") == 50);
        CHECK(f->objectAt("theme") != nullptr);
    }
    // One frame of a layer out at a time.
    CHECK(!link.paintGlobus("snow", frame, now + 40));
    double id = lastRequest(p, "globus.paint");
    link.onLine("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string((int)id) +
                    R"(,"result":{"ops":[["brush","#ffffff"],["ellipse",10,10,3,3]]}})",
                now + 50);
    CHECK(painted.size() == 1 && painted[0].first == "snow" && painted[0].second == 2);
    // The pointer gone: no pointer in the frame.
    frame.pointerIn = false;
    CHECK(link.paintGlobus("snow", frame, now + 60));
    asked = p.all("globus.paint");
    CHECK(asked.size() == 2 && asked[1]->member("pointer") == nullptr);
    // An answer never comes: asked again after PAINT_WAIT_MS.
    CHECK(!link.paintGlobus("snow", frame, now + 60 + PAINT_WAIT_MS - 1));
    CHECK(link.paintGlobus("snow", frame, now + 60 + PAINT_WAIT_MS));
    // Ops it won't take leave the layer empty and say why.
    id = lastRequest(p, "globus.paint");
    link.onLine("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string((int)id) + R"(,"result":{"ops":[["spline",1]]}})",
                now + 6000);
    CHECK(painted.size() == 2 && painted[1].second == 0 && !link.problem().empty());
    // Removed while a frame is out: its answer is let go.
    CHECK(link.paintGlobus("snow", frame, now + 6100));
    id = lastRequest(p, "globus.paint");
    request(link, 4, "globus.remove", R"({"layer":"snow"})", now + 6110);
    link.onLine("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string((int)id) + R"(,"result":{"ops":[]}})", now + 6120);
    CHECK(painted.size() == 2);
    CHECK(!link.paintGlobus("snow", frame, now + 6130));
}

} // namespace

int main()
{
    testPlaces();
    testMarks();
    testLayers();
    testOnScreen();
    testSpotsAndHover();
    testLink();
    testPaintedLayers();
    return ragtime_test::finish();
}
