// A layout being changed by hand: what is picked, and what a press, a drag
// and the keys do to it. No window here: the app hands over where the pointer
// is, in the picture's pixels, and draws what this says.
//
// It does what SSTVAE's overlay editor does (native/gui/overlay_editor, by
// Andrew Rodland (KC2G) and others; see Layout.h), for a picture of any
// shape and with no toolkit in it.
#ifndef RAGTIME_OVERLAY_COMPOSER_H
#define RAGTIME_OVERLAY_COMPOSER_H

#include <array>
#include <memory>
#include <string>

#include "ragtime/overlay/Layout.h"
#include "ragtime/overlay/Paint.h"

namespace ragtime::overlay
{

struct Point
{
    double x = 0.0;
    double y = 0.0;
};

class Composer
{
public:
    explicit Composer(std::shared_ptr<Painter> painter);

    // The picture's size: where items lie follows it.
    void setCanvas(int width, int height);
    int width() const { return width_; }
    int height() const { return height_; }

    // The layout as typed, its fields not filled.
    const Layout& layout() const { return layout_; }
    void setLayout(Layout layout);
    // What the fields are filled with where items are measured and painted.
    void setFields(Fields fields) { fields_ = std::move(fields); }
    const Fields& fields() const { return fields_; }
    // The layout over a picture, as it will be sent.
    picture::Image paint(const picture::Image& base);

    // The one picked (-1 for none), to change in place.
    int picked() const { return picked_; }
    void pick(int index);
    Item* item();
    template <typename T>
    T* itemAs()
    {
        Item* i = item();
        return i == nullptr ? nullptr : std::get_if<T>(i);
    }

    // New ones, on top and picked.
    void add(Item item);
    void addText(const std::string& text);
    void addBox();
    void addPicture(const std::string& source);
    void remove();

    // The picked one moved among the others: to the top or the bottom, or
    // one place. False if it is there already.
    enum class Order
    {
        Front,
        Up,
        Down,
        Back
    };
    bool canOrder(Order order) const;
    bool order(Order order);

    // The grips round the picked one: its corners, which make it bigger or
    // smaller, and one clear of its top edge, which turns it. grip is their
    // size in the picture's pixels (they are drawn in the screen's).
    struct Grips
    {
        std::array<Point, 4> corners;       // from the top left, clockwise, turned with it
        Point turn;
    };
    bool grips(double grip, Grips& out);

    // What is under a point.
    enum class Part
    {
        Nothing,
        Inside,     // an item, picked or not
        Corner,     // the picked one's
        Turn
    };
    struct Hit
    {
        Part part = Part::Nothing;
        int index = -1;
        int corner = -1;
    };
    Hit hit(Point at, double grip);

    // The pointer pressed (picking what is under it, or nothing), moved and
    // let go. shape keeps a box's proportions as its corner is dragged (text
    // and pictures always keep theirs), and turns by steps of 15 degrees.
    // True if the picture changed.
    void press(Point at, double grip);
    bool drag(Point to, bool shape);
    void release() { part_ = Part::Nothing; }
    bool dragging() const { return part_ != Part::Nothing; }

    // The keys: by so many of the picture's pixels; times this; degrees,
    // counter-clockwise.
    bool nudge(double dx, double dy);
    bool scale(double by);
    bool turn(double degrees);

private:
    Item shown(const Item& item) const;
    Box boxAt(int index);
    // The picked item with its size times sx and sy, kept in bounds.
    static Item sized(const Item& from, double sx, double sy);
    // The picked item moved so its box's middle is there.
    void place(Point middle);

    std::shared_ptr<Painter> painter_;
    Layout layout_;
    Fields fields_;
    int width_ = 640;
    int height_ = 480;
    int picked_ = -1;

    // A drag: what was pressed, and how things stood.
    Part part_ = Part::Nothing;
    int corner_ = -1;
    Point from_;
    Item was_;
    Box boxWas_;
};

// An item's turn, in degrees, -180 to 180.
double rotationOf(const Item& item);
void setRotation(Item& item, double degrees);

} // namespace ragtime::overlay

#endif
