#include "AndroidGlobus.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "ragtime/globus/Sun.h"

namespace ragtime::android
{
using namespace globus;

namespace
{
// As GlobusView has them: how long the path takes to curl out from our dot
// to the station, and where the globe looks before it knows any square.
constexpr double PATH_SECONDS = 1.6;
constexpr int PATH_SEGMENTS = 96;
const LatLon NOWHERE_YET{30.0, -40.0};

// Eases the path out quickly and in slowly, like the globe.
double eased(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return 1.0 - std::pow(1.0 - t, 3.0);
}

void put(std::vector<float>& out, const std::vector<Outline>& runs)
{
    out.push_back((float)runs.size());
    for (const Outline& run : runs)
    {
        out.push_back((float)run.size());
        for (const Point& p : run)
        {
            out.push_back((float)p.x);
            out.push_back((float)p.y);
        }
    }
}
} // namespace

GlobusScene::GlobusScene()
{
    zoom_ = globusZoom(window_);
    roller_.setBackOff(window_.width / 2.0);
    roller_.jump(fitted());
}

View GlobusScene::fitted() const
{
    if (showsPath()) return framePath(homeAt_, pickedAt_, window_, zoom_);
    View view;
    view.radius = zoom_.standard;
    view.attitude = lookingAt(toVector(havePicked_ ? pickedAt_ : haveHome_ ? homeAt_ : NOWHERE_YET));
    return view;
}

void GlobusScene::rollToFit()
{
    const View view = fitted();
    roller_.rollTo(view, showsPath() ? magnetFor(homeAt_, pickedAt_) : view.attitude.up);
}

void GlobusScene::resize(double width, double height)
{
    std::lock_guard<std::mutex> hold(mutex_);
    if (width < 1.0 || height < 1.0 || (sized_ && width == window_.width && height == window_.height)) return;
    const Zoom before = zoom_;
    window_.width = width;
    window_.height = height;
    zoom_ = globusZoom(window_);
    roller_.setBackOff(width / 2.0);
    if (sized_) roller_.scaleBy(zoom_.standard / before.standard);
    else roller_.jump(fitted());
    sized_ = true;
}

void GlobusScene::show(const std::string& home, const std::vector<Station>& stations, const std::string& picked)
{
    std::lock_guard<std::mutex> hold(mutex_);
    dots_.clear();
    std::string pickedLocator;
    for (const Station& s : stations)
    {
        if (!picked.empty() && s.call == picked) pickedLocator = s.locator;
        LatLon where;
        if (locatorCentre(s.locator, where)) dots_.push_back({s.call, where});
    }
    const bool homeMoved = home != home_;
    const bool pickedMoved = picked != picked_ || pickedLocator != pickedLocator_;
    if (!homeMoved && !pickedMoved) return;
    home_ = home;
    picked_ = picked;
    pickedLocator_ = pickedLocator;
    haveHome_ = locatorCentre(home, homeAt_);
    const bool had = havePicked_;
    havePicked_ = locatorCentre(pickedLocator, pickedAt_);
    if (!placed_ && (haveHome_ || havePicked_))
    {
        // The first square it is given, it starts at: no rolling to get there.
        roller_.jump(fitted());
        placed_ = true;
        pathDrawn_ = 1.0;
        return;
    }
    if (pickedMoved && !havePicked_ && !homeMoved)
    {
        // Picked off, or one with no square: the path goes with the last
        // one's, and the globe is let go where it is.
        if (had) roller_.coast();
        return;
    }
    if (pickedMoved) pathDrawn_ = 0.0;
    rollToFit();
}

bool GlobusScene::grab(double x, double y)
{
    std::lock_guard<std::mutex> hold(mutex_);
    if (!roller_.grab(x - window_.width / 2.0, window_.height / 2.0 - y)) return false;
    // With no path to show nothing draws the globe back: let go, it spins.
    if (!showsPath()) roller_.coast();
    return true;
}

void GlobusScene::dragTo(double x, double y)
{
    std::lock_guard<std::mutex> hold(mutex_);
    if (roller_.held()) roller_.dragTo(x - window_.width / 2.0, window_.height / 2.0 - y);
}

void GlobusScene::letGo()
{
    std::lock_guard<std::mutex> hold(mutex_);
    roller_.letGo();
}

void GlobusScene::zoomBy(double factor)
{
    std::lock_guard<std::mutex> hold(mutex_);
    if (!(factor > 0.0) || !std::isfinite(factor)) return;
    roller_.zoomTo(std::clamp(roller_.target().radius * factor, zoom_.farthest, zoom_.closest));
}

void GlobusScene::fit()
{
    std::lock_guard<std::mutex> hold(mutex_);
    rollToFit();
}

bool GlobusScene::step(double seconds, int64_t unixSeconds)
{
    std::lock_guard<std::mutex> hold(mutex_);
    sun_ = subsolarPoint(unixSeconds);
    seconds = std::clamp(seconds, 0.0, 0.1);
    roller_.step(seconds);
    pathDrawn_ = std::min(1.0, pathDrawn_ + seconds / PATH_SECONDS);
    return roller_.moving() || (showsPath() && pathDrawn_ < 1.0);
}

std::vector<float> GlobusScene::frame() const
{
    std::lock_guard<std::mutex> hold(mutex_);
    const View view = roller_.view();
    std::vector<float> out;
    out.reserve(32768);
    out.push_back((float)(window_.width / 2.0));
    out.push_back((float)(window_.height / 2.0));
    out.push_back((float)view.radius);
    put(out, landOutlines(view, window_));
    put(out, lakeOutlines(view, window_));
    put(out, graticule(view, window_, 30));
    put(out, admin1Lines(view, window_));
    put(out, borderLines(view, window_));
    put(out, coastLines(view, window_));
    put(out, lakeShores(view, window_));

    // The near side of the path, as far as it has curled out so far.
    std::vector<Outline> path;
    if (showsPath() && pathDrawn_ > 0.0)
    {
        const std::vector<Vec3> points = greatCircle(toVector(homeAt_), toVector(pickedAt_), PATH_SEGMENTS);
        const double reach = eased(pathDrawn_) * PATH_SEGMENTS;
        std::vector<Vec3> drawn(points.begin(), points.begin() + (std::ptrdiff_t)std::min<size_t>((size_t)reach + 1, points.size()));
        if (drawn.size() < points.size())
        {
            // The last piece, part of a segment.
            const double f = reach - std::floor(reach);
            const Vec3 a = drawn.back(), b = points[drawn.size()];
            drawn.push_back(Vec3{a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f});
        }
        path = nearRuns(drawn, view, window_);
    }
    put(out, path);

    // The other stations, then the one picked and home on top.
    const size_t count = out.size();
    float dots = 0;
    out.push_back(dots);
    auto dot = [&](const LatLon& at, Dot kind) {
        const Vec3 v = toVector(at);
        if (toView(view.attitude, v).z <= 0.0) return;
        const Point p = onScreen(view, window_, v);
        out.push_back((float)p.x);
        out.push_back((float)p.y);
        out.push_back((float)kind);
        dots++;
    };
    for (const Placed& s : dots_)
        if (s.call != picked_) dot(s.at, StationDot);
    if (havePicked_) dot(pickedAt_, PickedDot);
    if (haveHome_) dot(homeAt_, HomeDot);
    out[count] = dots;
    return out;
}

std::vector<uint8_t> GlobusScene::light() const
{
    Overlay overlay;
    {
        std::lock_guard<std::mutex> hold(mutex_);
        if (!sized_) return {};
        // One pixel a dp: the light has no edges but the rim, which the
        // drawing's own sea and land set.
        lightOverlay(roller_.view(), window_, sun_, 1.0, overlay);
    }
    if (overlay.width <= 0 || overlay.height <= 0) return {};
    const size_t pixels = (size_t)overlay.width * (size_t)overlay.height;
    std::vector<uint8_t> out(8 + pixels * 4);
    for (int i = 0; i < 4; i++)
    {
        out[(size_t)i] = (uint8_t)((unsigned)overlay.width >> (8 * i));
        out[(size_t)i + 4] = (uint8_t)((unsigned)overlay.height >> (8 * i));
    }
    for (size_t i = 0; i < pixels; i++)
    {
        const unsigned alpha = overlay.alpha[i];
        for (size_t c = 0; c < 3; c++) out[8 + i * 4 + c] = (uint8_t)((overlay.rgb[i * 3 + c] * alpha + 127) / 255);
        out[8 + i * 4 + 3] = (uint8_t)alpha;
    }
    return out;
}

std::string GlobusScene::stationAt(double x, double y, double reach) const
{
    std::lock_guard<std::mutex> hold(mutex_);
    const View view = roller_.view();
    std::string found;
    double nearest = reach;
    for (const Placed& s : dots_)
    {
        const Vec3 v = toVector(s.at);
        if (toView(view.attitude, v).z <= 0.0) continue;
        const Point p = onScreen(view, window_, v);
        const double d = std::hypot(p.x - x, p.y - y);
        if (d <= nearest)
        {
            nearest = d;
            found = s.call;
        }
    }
    return found;
}

std::string GlobusScene::caption() const
{
    std::lock_guard<std::mutex> hold(mutex_);
    if (tidyLocator(home_).empty() && picked_.empty()) return std::string();
    return globus::caption(home_, picked_, pickedLocator_);
}
} // namespace ragtime::android
