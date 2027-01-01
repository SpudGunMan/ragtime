// A crop being drawn by hand on a picture: a box moved by its middle, sized
// by its edges and corners, of any shape or kept to one. No window here: the
// app hands over where the pointer is, in the picture's pixels. Crop.h has
// the crops made with one press.
#ifndef RAGTIME_PICTURE_CROP_BOX_H
#define RAGTIME_PICTURE_CROP_BOX_H

#include "ragtime/picture/Crop.h"

namespace ragtime
{
namespace picture
{

// A part of a picture as fractions of it, so it holds for the picture at any
// size (as Sends keep it).
struct Part
{
    double x = 0.0;
    double y = 0.0;
    double width = 1.0;
    double height = 1.0;

    bool whole() const;
    bool operator==(const Part& o) const;
};
// That part of a picture width x height, in whole pixels, inside it and at
// least one each way; and back.
Rect partOf(const Part& part, int width, int height);
Part partFrom(const Rect& rect, int width, int height);

class CropBox
{
public:
    CropBox(int width, int height);

    // The least a side can be, in the picture's pixels.
    static constexpr int MIN_PIXELS = 16;

    Rect rect() const;
    bool whole() const;
    // A box, pushed inside the picture; the shape held is let go of if the
    // box isn't of it.
    void set(const Rect& rect);

    // Width over height to keep to, or 0 for any. The box becomes the
    // biggest of that shape inside the one there, about its middle.
    void setShape(double shape);
    double shape() const { return shape_; }

    // What a point is on: which edges move (-1 the left or top, 1 the right
    // or bottom, 0 neither; both 0 inside is the whole box). reach is how
    // near is near enough, in the picture's pixels.
    struct Hold
    {
        bool held = false;
        int across = 0;
        int down = 0;
    };
    Hold at(double x, double y, double reach) const;

    void press(double x, double y, double reach);
    // True if the box moved.
    bool drag(double x, double y);
    void release() { hold_ = Hold(); }
    bool dragging() const { return hold_.held; }

    // Smaller (under 1) or bigger about its middle, as the wheel does.
    void zoom(double by);

private:
    void moveTo(double x, double y);

    double fullWidth_;
    double fullHeight_;
    double x_ = 0.0;
    double y_ = 0.0;
    double w_;
    double h_;
    double shape_ = 0.0;
    Hold hold_;
    double fromX_ = 0.0, fromY_ = 0.0;
    double wasX_ = 0.0, wasY_ = 0.0, wasW_ = 0.0, wasH_ = 0.0;
};

} // namespace picture
} // namespace ragtime

#endif
