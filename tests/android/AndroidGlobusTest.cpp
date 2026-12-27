// Globus on the phone, with no phone: the scene's frame read back as
// Raggety's Globus.kt reads it, the light, the finger's strokes and the taps.
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "AndroidGlobus.h"
#include "Check.h"

using ragtime::android::GlobusScene;

namespace
{
// 2026-03-20 18:00 UTC, an equinox: the sun is over about 90° W.
constexpr int64_t EQUINOX = 1774029600;

struct Frame
{
    double x = 0, y = 0, radius = 0;
    std::vector<std::vector<std::vector<std::pair<double, double>>>> sections;
    struct Dot
    {
        double x, y;
        int kind;
    };
    std::vector<Dot> dots;
};

Frame read(const GlobusScene& scene)
{
    const std::vector<float> in = scene.frame();
    size_t at = 0;
    auto next = [&]() {
        CHECK(at < in.size());
        return at < in.size() ? (double)in[at++] : 0.0;
    };
    Frame f;
    f.x = next();
    f.y = next();
    f.radius = next();
    for (int s = 0; s < GlobusScene::SECTIONS; s++)
    {
        f.sections.emplace_back((size_t)next());
        for (auto& run : f.sections.back())
        {
            const size_t points = (size_t)next();
            for (size_t i = 0; i < points; i++)
            {
                const double x = next();
                run.emplace_back(x, next());
            }
        }
    }
    const size_t dots = (size_t)next();
    for (size_t i = 0; i < dots; i++)
    {
        const double x = next(), y = next();
        f.dots.push_back({x, y, (int)next()});
    }
    CHECK_EQ(at, in.size());
    return f;
}

// Steps it until it rests, at most a minute of its time.
bool settle(GlobusScene& scene)
{
    for (int i = 0; i < 3000; i++)
        if (!scene.step(0.02, EQUINOX)) return true;
    return false;
}

const std::vector<GlobusScene::Station> NET = {{"W1QSO", "FN42"}, {"K7QTH", "CN87"}, {"DL3QRM", "JO62"}, {"N0GRID", ""}};
} // namespace

int main()
{
    GlobusScene scene;
    CHECK(scene.light().empty());
    CHECK_EQ(scene.caption(), std::string());
    scene.resize(360, 300);
    scene.show("CN87", NET, "");
    // It starts at our square, at rest.
    CHECK(settle(scene));
    Frame f = read(scene);
    CHECK_EQ(f.x, 180.0);
    CHECK_EQ(f.y, 150.0);
    CHECK(f.radius > 100 && f.radius <= 150);
    CHECK(!f.sections[GlobusScene::Land].empty());
    CHECK(!f.sections[GlobusScene::Lakes].empty());
    CHECK(!f.sections[GlobusScene::Coasts].empty());
    CHECK(!f.sections[GlobusScene::Borders].empty());
    CHECK(!f.sections[GlobusScene::Admin1].empty());
    CHECK(!f.sections[GlobusScene::Graticule].empty());
    CHECK(f.sections[GlobusScene::Path].empty());
    // Home in the middle and on top; a station with no square has no dot.
    CHECK(!f.dots.empty() && f.dots.back().kind == GlobusScene::HomeDot);
    CHECK(std::hypot(f.dots.back().x - 180, f.dots.back().y - 150) < 2.0);
    CHECK(f.dots.size() >= 3 && f.dots.size() <= 4);
    CHECK_EQ(scene.caption(), std::string("CN87"));

    // A tap by a dot is that station; by none, nothing.
    const Frame::Dot east = f.dots.front(); // W1QSO, the first drawn
    CHECK_EQ(scene.stationAt(east.x + 8, east.y - 8, 24), std::string("W1QSO"));
    CHECK_EQ(scene.stationAt(5, 5, 24), std::string());

    // Picked, its path curls out from home while the globe rolls to it.
    scene.show("CN87", NET, "DL3QRM");
    CHECK(scene.step(0.02, EQUINOX));
    for (int i = 0; i < 20; i++) scene.step(0.02, EQUINOX);
    CHECK(settle(scene));
    f = read(scene);
    CHECK(!f.sections[GlobusScene::Path].empty());
    CHECK_EQ(f.dots[f.dots.size() - 2].kind, (int)GlobusScene::PickedDot);
    const Frame::Dot berlin = f.dots[f.dots.size() - 2], home = f.dots.back();
    CHECK(berlin.x > 0 && berlin.x < 360 && berlin.y > 0 && berlin.y < 300);
    CHECK(home.x > 0 && home.x < 360 && home.y > 0 && home.y < 300);
    if (!f.sections[GlobusScene::Path].empty())
    {
        const auto& path = f.sections[GlobusScene::Path];
        CHECK(std::hypot(path.front().front().first - home.x, path.front().front().second - home.y) < 1.0);
        CHECK(std::hypot(path.back().back().first - berlin.x, path.back().back().second - berlin.y) < 1.0);
    }
    CHECK(scene.caption().find("DL3QRM \xc2\xb7 JO62 \xc2\xb7 ") == 0);
    CHECK(scene.caption().find(" km \xc2\xb7 ") != std::string::npos);

    // Another snapshot with nothing new leaves it at rest.
    scene.show("CN87", NET, "DL3QRM");
    CHECK(!scene.step(0.02, EQUINOX));
    // One with no square: its call alone, and no path.
    scene.show("CN87", NET, "N0GRID");
    CHECK_EQ(scene.caption(), std::string("N0GRID"));
    CHECK(read(scene).sections[GlobusScene::Path].empty());

    // Dragged, the point under the finger follows it; off the globe there
    // is nothing to hold. A pinch comes closer, and fit goes back.
    scene.show("CN87", NET, "");
    scene.fit();
    CHECK(settle(scene));
    CHECK(!scene.grab(2, 2));
    f = read(scene);
    const Frame::Dot from = f.dots.back();
    CHECK(scene.grab(from.x, from.y));
    for (int i = 1; i <= 40; i++)
    {
        scene.dragTo(from.x + i, from.y);
        scene.step(0.02, EQUINOX);
    }
    for (int i = 0; i < 50; i++) scene.step(0.02, EQUINOX);
    f = read(scene);
    CHECK(std::hypot(f.dots.back().x - (from.x + 40), f.dots.back().y - from.y) < 6.0);
    scene.letGo();
    settle(scene);
    const double before = read(scene).radius;
    scene.zoomBy(2.0);
    scene.zoomBy(0.0);
    scene.zoomBy(std::nan(""));
    CHECK(settle(scene));
    CHECK(read(scene).radius > before * 1.8);
    scene.zoomBy(1e6);
    CHECK(settle(scene));
    CHECK(read(scene).radius < 150.0 * 9);
    scene.fit();
    CHECK(settle(scene));
    f = read(scene);
    CHECK(std::hypot(f.dots.back().x - 180, f.dots.back().y - 150) < 2.0);
    CHECK(f.radius <= 150);

    // The light: one pixel a dp, clear off the globe, darker by night. At
    // the equinox, 18:00 UTC, Seattle is lit and its far east is not.
    const std::vector<uint8_t> light = scene.light();
    CHECK_EQ(light.size(), (size_t)(8 + 360 * 300 * 4));
    CHECK_EQ((int)light[0] + 256 * light[1], 360);
    CHECK_EQ((int)light[4] + 256 * light[5], 300);
    auto alpha = [&](int x, int y) { return (int)light[8 + ((size_t)y * 360 + (size_t)x) * 4 + 3]; };
    CHECK_EQ(alpha(1, 1), 0);
    CHECK(alpha(180, 150) < 60);
    int darkest = 0;
    for (size_t i = 0; i < 360 * 300; i++)
    {
        const uint8_t* p = &light[8 + i * 4];
        darkest = std::max(darkest, (int)p[3]);
        CHECK(p[0] <= p[3] && p[1] <= p[3] && p[2] <= p[3]);
    }
    CHECK(darkest > 150);

    // Turned the phone over: the globe fits the new pane, where it was.
    scene.resize(500, 180);
    f = read(scene);
    CHECK_EQ(f.x, 250.0);
    CHECK(f.radius <= 90);
    scene.resize(0, 0);
    CHECK_EQ(read(scene).x, 250.0);

    // Nowhere yet: the globe all the same.
    GlobusScene bare;
    bare.resize(300, 300);
    bare.show("", {}, "");
    CHECK(!read(bare).sections[GlobusScene::Land].empty());
    CHECK(read(bare).dots.empty());

    const auto start = std::chrono::steady_clock::now();
    size_t floats = 0;
    for (int i = 0; i < 50; i++)
    {
        floats += scene.frame().size();
        floats += scene.light().size();
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 50;
    std::printf("a frame takes %.1f ms here, %zu numbers\n", ms, floats / 50);
    return ragtime_test::finish();
}
