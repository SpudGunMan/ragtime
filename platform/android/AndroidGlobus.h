// Globus on the phone: the desktop's globe (app/src/globus/GlobusView) with
// Android's canvas in place of wx's. The sums are core's (globus/Globe.h,
// globus/Sun.h): this holds what is shown and which way it is turned, takes
// the finger's strokes, and gives the drawing as runs of points and a
// picture of the light to lay over it. No JNI here, so it is tested on the
// desktop (tests/android/AndroidGlobusTest.cpp).
#ifndef RAGTIME_ANDROID_GLOBUS_H
#define RAGTIME_ANDROID_GLOBUS_H

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "ragtime/globus/Globe.h"

namespace ragtime::android
{
// Coordinates are the pane's, from its top left corner, in the units
// resize() was given (dp). Every call may come from any thread.
class GlobusScene
{
public:
    // What a section of the frame is, in the order they are drawn: land and
    // lakes are filled, the rest are lines. The light goes over the lakes
    // and under the graticule.
    enum Section
    {
        Land,
        Lakes,
        Graticule,
        Admin1,
        Borders,
        Coasts,
        Shores,
        Path,
        SECTIONS
    };
    enum Dot
    {
        StationDot,
        PickedDot,
        HomeDot
    };
    struct Station
    {
        std::string call;
        std::string locator;
    };

    GlobusScene();

    void resize(double width, double height);
    // What there is to show: our square, the stations heard, and the one
    // picked ("" for none), whose path from home is drawn. The first square
    // given, the globe starts at; after that it rolls to what changed.
    void show(const std::string& home, const std::vector<Station>& stations, const std::string& picked);

    // A finger down at a point (whether the globe is there to hold), moved
    // while holding it, and up again: the globe keeps the spin it was given.
    bool grab(double x, double y);
    void dragTo(double x, double y);
    void letGo();
    // Closer by a factor (a pinch), within what the globe allows.
    void zoomBy(double factor);
    // Back to the view that best shows the path, or our square.
    void fit();

    // On by seconds, lit for unixSeconds. Whether it is still moving.
    bool step(double seconds, int64_t unixSeconds);

    // The globe as it stands: the middle's x and y and the radius; then
    // each Section, as a count of runs and for each a count of points and
    // the points' x and y; then a count of dots, each its x, y and Dot, in
    // the order to draw them.
    std::vector<float> frame() const;
    // The light to lay over the sea and land, over the whole pane: width
    // and height (4 bytes each, little-endian), then rows of RGBA, the
    // colours multiplied by the alpha as Android's bitmaps have them. Empty
    // before resize().
    std::vector<uint8_t> light() const;

    // The nearest station's dot within reach of a point, or "".
    std::string stationAt(double x, double y, double reach) const;
    // "W1AW · FN31 · 3,951 km · 81°", or our own square, or "".
    std::string caption() const;

private:
    struct Placed
    {
        std::string call;
        globus::LatLon at;
    };
    bool showsPath() const { return haveHome_ && havePicked_; }
    globus::View fitted() const;
    void rollToFit();

    mutable std::mutex mutex_;
    globus::Window window_;
    globus::Zoom zoom_;
    globus::Roller roller_;
    globus::LatLon sun_;
    std::vector<Placed> dots_;
    std::string home_, picked_, pickedLocator_;
    globus::LatLon homeAt_, pickedAt_;
    bool haveHome_ = false;
    bool havePicked_ = false;
    bool sized_ = false;
    bool placed_ = false;
    double pathDrawn_ = 1.0;    // how far the path has curled out, 0 to 1
};
} // namespace ragtime::android
#endif
