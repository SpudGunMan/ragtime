#include "ragtime/picture/CropBox.h"

#include <algorithm>
#include <cmath>

namespace ragtime
{
namespace picture
{

namespace
{

double within(double v, double low, double high)
{
    return std::max(low, std::min(high, v));
}

} // namespace

bool Part::whole() const
{
    return x <= 0.0 && y <= 0.0 && width >= 1.0 && height >= 1.0;
}

bool Part::operator==(const Part& o) const
{
    const auto same = [](double a, double b) { return std::fabs(a - b) < 1e-6; };
    return same(x, o.x) && same(y, o.y) && same(width, o.width) && same(height, o.height);
}

Rect partOf(const Part& part, int width, int height)
{
    const int x0 = (int)within(std::lround(part.x * width), 0, width - 1);
    const int y0 = (int)within(std::lround(part.y * height), 0, height - 1);
    const int x1 = (int)within(std::lround((part.x + part.width) * width), x0 + 1, width);
    const int y1 = (int)within(std::lround((part.y + part.height) * height), y0 + 1, height);
    return Rect{x0, y0, x1 - x0, y1 - y0};
}

Part partFrom(const Rect& rect, int width, int height)
{
    if (width <= 0 || height <= 0) return Part();
    return Part{(double)rect.x / width, (double)rect.y / height, (double)rect.width / width,
                (double)rect.height / height};
}

CropBox::CropBox(int width, int height)
    : fullWidth_(std::max(1, width))
    , fullHeight_(std::max(1, height))
    , w_(fullWidth_)
    , h_(fullHeight_)
{
}

Rect CropBox::rect() const
{
    return partOf(Part{x_ / fullWidth_, y_ / fullHeight_, w_ / fullWidth_, h_ / fullHeight_}, (int)fullWidth_,
                  (int)fullHeight_);
}

bool CropBox::whole() const
{
    return rect() == Rect{0, 0, (int)fullWidth_, (int)fullHeight_};
}

void CropBox::moveTo(double x, double y)
{
    x_ = within(x, 0.0, fullWidth_ - w_);
    y_ = within(y, 0.0, fullHeight_ - h_);
}

void CropBox::set(const Rect& rect)
{
    release();
    w_ = within(rect.width, std::min((double)MIN_PIXELS, fullWidth_), fullWidth_);
    h_ = within(rect.height, std::min((double)MIN_PIXELS, fullHeight_), fullHeight_);
    moveTo(rect.x, rect.y);
    if (shape_ > 0.0 && std::fabs(w_ - h_ * shape_) > 1.5) shape_ = 0.0;
}

void CropBox::setShape(double shape)
{
    shape_ = shape > 0.0 ? shape : 0.0;
    release();
    if (shape_ <= 0.0) return;
    const double mx = x_ + w_ / 2.0, my = y_ + h_ / 2.0;
    const double w = std::min(w_, h_ * shape_);
    w_ = w;
    h_ = w / shape_;
    moveTo(mx - w_ / 2.0, my - h_ / 2.0);
}

CropBox::Hold CropBox::at(double x, double y, double reach) const
{
    Hold hold;
    if (x < x_ - reach || y < y_ - reach || x > x_ + w_ + reach || y > y_ + h_ + reach) return hold;
    hold.held = true;
    // In a box too small to have a middle, the nearer edge.
    const double rx = std::min(reach, w_ / 3.0), ry = std::min(reach, h_ / 3.0);
    if (x < x_ + rx) hold.across = -1;
    if (x > x_ + w_ - rx) hold.across = 1;
    if (y < y_ + ry) hold.down = -1;
    if (y > y_ + h_ - ry) hold.down = 1;
    return hold;
}

void CropBox::press(double x, double y, double reach)
{
    hold_ = at(x, y, reach);
    fromX_ = x;
    fromY_ = y;
    wasX_ = x_;
    wasY_ = y_;
    wasW_ = w_;
    wasH_ = h_;
}

bool CropBox::drag(double x, double y)
{
    if (!hold_.held) return false;
    const double dx = x - fromX_, dy = y - fromY_;
    const double beforeX = x_, beforeY = y_, beforeW = w_, beforeH = h_;
    if (hold_.across == 0 && hold_.down == 0)
    {
        moveTo(wasX_ + dx, wasY_ + dy);
        return x_ != beforeX || y_ != beforeY;
    }
    // The room each side has: from the edge that stays to the picture's, or
    // about the middle for a side that isn't held.
    const double right = wasX_ + wasW_, bottom = wasY_ + wasH_;
    const double mx = wasX_ + wasW_ / 2.0, my = wasY_ + wasH_ / 2.0;
    const double roomW = hold_.across < 0 ? right : hold_.across > 0 ? fullWidth_ - wasX_
                                                                     : 2.0 * std::min(mx, fullWidth_ - mx);
    const double roomH = hold_.down < 0 ? bottom : hold_.down > 0 ? fullHeight_ - wasY_
                                                                  : 2.0 * std::min(my, fullHeight_ - my);
    const double leastW = std::min((double)MIN_PIXELS, fullWidth_), leastH = std::min((double)MIN_PIXELS, fullHeight_);
    double w = wasW_ + hold_.across * dx, h = wasH_ + hold_.down * dy;
    if (shape_ > 0.0)
    {
        // The side pulled further sets the size; the other follows.
        if (hold_.across == 0)
            w = h * shape_;
        else if (hold_.down != 0)
            w = std::max(w, h * shape_);
        w = within(w, std::max(leastW, leastH * shape_), std::min(roomW, roomH * shape_));
        h = w / shape_;
    }
    else
    {
        w = within(w, leastW, roomW);
        h = within(h, leastH, roomH);
    }
    w_ = w;
    h_ = h;
    moveTo(hold_.across < 0 ? right - w : hold_.across > 0 ? wasX_ : mx - w / 2.0,
           hold_.down < 0 ? bottom - h : hold_.down > 0 ? wasY_ : my - h / 2.0);
    return x_ != beforeX || y_ != beforeY || w_ != beforeW || h_ != beforeH;
}

void CropBox::zoom(double by)
{
    if (!(by > 0.0)) return;
    release();
    const double mx = x_ + w_ / 2.0, my = y_ + h_ / 2.0;
    const double most = std::min(fullWidth_ / w_, fullHeight_ / h_);
    const double least = std::max(std::min((double)MIN_PIXELS, fullWidth_) / w_,
                                  std::min((double)MIN_PIXELS, fullHeight_) / h_);
    if (least > most) return;
    by = within(by, std::min(1.0, least), std::max(1.0, most));
    w_ *= by;
    h_ *= by;
    moveTo(mx - w_ / 2.0, my - h_ / 2.0);
}

} // namespace picture
} // namespace ragtime
