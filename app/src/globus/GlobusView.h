#ifndef RAGTIME_GLOBUS_VIEW_H
#define RAGTIME_GLOBUS_VIEW_H

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <wx/bitmap.h>
#include <wx/timer.h>
#include <wx/window.h>

#include "ragtime/globus/Globe.h"
#include "ragtime/globus/Sun.h"
#include "ragtime/plugin/Globus.h"

class wxGraphicsContext;

// The globe itself: the earth, lit from where the sun is overhead so the
// greyline shows, with the path to the picked station as a red great
// circle, our own square a navy dot and the other stations red dots.
//
// Given our square and a station's it rolls and comes in to show the
// whole path with room round it, north up when it can, and eases to a
// stop (globus::globusZoom); the path curling out from our dot to the station. Dragged it
// spins, and with only our own square to show it coasts on until the fluid
// stops it; held, it stops almost at once. The mouse wheel zooms in and
// out; a double click fits the path again. It is ported from Glissando's
// map ball, and the sums are in ragtime/globus/Globe.h and Sun.h.
//
// A station picked in Recent work blinks yellow, so it stands out from the
// red dots of the stations heard. The locator of the subsquare under the
// pointer shows in the lower right corner.
//
// Plugins draw on it too (docs/PLUGINS.md, "Globus"): their layers go over
// the land and the sunlight and under the path and the dots. A painted
// layer the plugin paints itself, frame by frame, in the window's pixels:
// asked for a frame as often as it wants and whenever the globe moves, and
// told the globe's attitude, zoom and the pointer; one that is "above" goes
// over the path and the dots, as a sky. A click (a
// press and release with the globe not turned between), the pointer
// moving over it and a right-click are handed up with where on the earth
// they are, the station's dot there and each plugin's mark there.
class GlobusView : public wxWindow
{
public:
    // A station's dot: its callsign, square, and whether the square is
    // current.
    struct Dot
    {
        std::string call;
        std::string locator;
        bool current = true;
        bool operator==(const Dot& o) const { return call == o.call && locator == o.locator && current == o.current; }
    };

    // A plugin's layer, to draw.
    struct PluginLayer
    {
        std::string plugin;     // its id
        ragtime::plugin::GlobusLayer layer;
    };

    // Where the pointer is: spot as a plugin hears it (no mark), the topmost
    // mark with an id under it for each plugin (plugin id: layer, mark id),
    // and where in the window.
    struct Pointer
    {
        ragtime::plugin::GlobusSpot spot;
        std::map<std::string, std::pair<std::string, std::string>> marks;
        std::string tip;        // the topmost plugin mark's tip there
        wxPoint at;
    };

    explicit GlobusView(wxWindow* parent, wxWindowID id = wxID_ANY);

    // Our locator, and the picked station's, either possibly empty, with
    // whether the station's came from it this contact (an older one shows
    // dim), and whether its dot blinks yellow. The globe rolls when they
    // change; the first ones it is given, it starts at. Until then it shows
    // the North Atlantic.
    void setLocators(const std::string& home, const std::string& station, bool stationCurrent = true,
                     bool blink = false);

    // The squares of the other stations in the station list, each with
    // whether it is current: red dots, faint for an old square.
    void setStations(const std::vector<Dot>& stations);

    // The plugins' layers the operator lets show, bottom first.
    void setPluginLayers(std::vector<PluginLayer> layers);

    // A click on the globe; the pointer over it, moved to something new
    // (spot.off when it leaves); a right-click on it.
    void onClick(std::function<void(const Pointer&)> callback) { onClick_ = std::move(callback); }
    void onHover(std::function<void(const Pointer&)> callback) { onHover_ = std::move(callback); }
    void onMenu(std::function<void(const Pointer&)> callback) { onMenu_ = std::move(callback); }

    // Where the globe is looking, to roll there (Centre here).
    void centreOn(const ragtime::globus::LatLon& at);

    // The moment the globe is lit for, in seconds since 1970 UTC.
    void setTime(std::int64_t unixSeconds);

    // Painted layers (docs/PLUGINS.md, "Painted layers"). askPaint asks a
    // plugin for a frame of one, false when none was asked (one is out
    // still); the frame comes back to layerPainted, and replay draws it.
    using PaintAsker = std::function<bool(const std::string& plugin, const std::string& layer,
                                          const ragtime::plugin::GlobusFrame& frame)>;
    using PaintReplay = std::function<void(wxGraphicsContext* gc, const std::string& plugin,
                                           const std::vector<ragtime::plugin::PaintOp>& ops)>;
    void onPaintLayer(PaintAsker ask, PaintReplay replay)
    {
        askPaint_ = std::move(ask);
        replay_ = std::move(replay);
    }
    void layerPainted(const std::string& plugin, const std::string& layer, std::vector<ragtime::plugin::PaintOp> ops);

    wxSize DoGetBestClientSize() const override;

private:
    void OnPaint(wxPaintEvent& event);
    void OnSize(wxSizeEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnMouseWheel(wxMouseEvent& event);
    void OnDoubleClick(wxMouseEvent& event);
    void OnMouseDown(wxMouseEvent& event);
    void OnMouseUp(wxMouseEvent& event);
    void OnMouseMove(wxMouseEvent& event);
    void OnCaptureLost(wxMouseCaptureLostEvent& event);
    void OnMouseLeave(wxMouseEvent& event);
    void OnRightUp(wxMouseEvent& event);

    // What is under a point of the window as the globe is now: false off
    // the globe.
    bool pointerAt(const wxPoint& at, const wxMouseEvent* keys, Pointer& out);
    // Tells onHover_ when what is under the pointer changed.
    void hoverChanged();
    // The plugins' marks as the view shows them, worked out again when the
    // view or the layers change.
    const std::vector<std::vector<ragtime::plugin::MarkOnScreen>>& marksOnScreen(const ragtime::globus::View& view);
    // Marks, and painted layers' frames: those under Ragtime's own marks,
    // or above them.
    void drawPluginLayers(wxGraphicsContext* gc, const ragtime::globus::View& view, bool above);
    // Asks the painted layers due a frame for one: how many were asked.
    int askPaints();
    // The painted layers' clock, at the fastest of them.
    void restartPaintClock();
    void drawTip(wxGraphicsContext* gc);

    // The locator under the pointer as the globe is now, or "" off it.
    std::string hovered() const;
    void drawHovered(wxGraphicsContext* gc, const std::string& locator);

    bool showsPath() const { return haveHome_ && haveStation_; }

    // The view that shows what we have best: the path, or one end of it;
    // and the magnet that draws the globe there.
    ragtime::globus::View fitted() const;
    ragtime::globus::Vec3 magnet() const;
    void rollTo(const ragtime::globus::View& view);
    void wake();

    // Where the mouse is, in pixels right and up from the window's middle.
    void pointer(const wxMouseEvent& event, double& x, double& y) const;

    const wxBitmap& lighting(const ragtime::globus::View& view, double scale);
    // The sea, the land, the sunlight and the lines.
    void drawEarth(wxGraphicsContext* gc, const ragtime::globus::View& view);
    // The same as a picture, made again when the view, the sun, the size
    // or the pane's colour changes.
    const wxBitmap& earthPicture(const ragtime::globus::View& view);

    ragtime::globus::Window window_;
    ragtime::globus::Zoom zoom_;
    ragtime::globus::Roller roller_;
    bool placed_ = false;           // the globe has been put at a grid square

    std::string home_;
    std::string station_;
    bool haveHome_ = false;
    bool haveStation_ = false;
    bool stationCurrent_ = true;
    ragtime::globus::LatLon homeAt_;
    ragtime::globus::LatLon stationAt_;
    std::vector<Dot> stations_;
    struct Placed
    {
        std::string call;
        ragtime::globus::LatLon at;
        bool current = true;
    };
    std::vector<Placed> dots_;

    std::vector<PluginLayer> layers_;
    std::vector<std::vector<ragtime::plugin::MarkOnScreen>> drawn_;   // per layer, per mark
    ragtime::globus::View drawnView_;
    ragtime::globus::Window drawnWindow_;
    bool drawnFresh_ = false;

    // Painted layers: each one's last frame, and when and for what view
    // it was last asked for one.
    struct Painting
    {
        std::vector<ragtime::plugin::PaintOp> ops;
        bool asked = false;
        std::uint64_t askedMs = 0;
        ragtime::globus::View askedView;
        ragtime::globus::Window askedWindow;
    };
    std::map<std::pair<std::string, std::string>, Painting> paintings_;    // (plugin, layer)
    PaintAsker askPaint_;
    PaintReplay replay_;
    wxTimer paintTimer_;
    int paintEveryMs_ = 0;
    // Frames asked as the globe moved, not yet back: the globe is drawn
    // when they are, so what is painted on it keeps up with it.
    int awaiting_ = 0;

    std::function<void(const Pointer&)> onClick_;
    std::function<void(const Pointer&)> onHover_;
    std::function<void(const Pointer&)> onMenu_;
    // A press on the globe that may be a click: where, and whether the
    // pointer has gone too far from it since.
    bool pressed_ = false;
    bool pressMoved_ = false;
    wxPoint pressAt_;
    std::string hoverKey_;          // what onHover_ last heard
    std::string tipShown_;          // a plugin mark's tip under the pointer
    double pathDrawn_ = 1.0;        // how much of the path is drawn so far, 0 to 1

    // The picked station's dot blinking, and which half of the blink it is in.
    bool blink_ = false;
    bool blinkLit_ = true;
    wxTimer blinkTimer_;

    // Where the pointer is over the window, and the locator shown for it.
    bool pointerIn_ = false;
    wxPoint pointerAt_;
    std::string hoveredShown_;
    bool helpHidden_ = false;       // the tooltip taken off while over the globe

    ragtime::globus::LatLon sun_;

    // The light, kept until the view, the sun or the size changes.
    ragtime::globus::Overlay overlay_;
    wxBitmap lightingBitmap_;
    ragtime::globus::View lightingView_;
    ragtime::globus::LatLon lightingSun_;
    double lightingScale_ = 0.0;
    ragtime::globus::Window lightingWindow_;

    wxBitmap earthBitmap_;
    ragtime::globus::View earthView_;
    ragtime::globus::LatLon earthSun_;
    double earthScale_ = 0.0;
    ragtime::globus::Window earthWindow_;
    wxColour earthBackground_;

    wxTimer timer_;
    long long lastTickMs_ = 0;
};

#endif
