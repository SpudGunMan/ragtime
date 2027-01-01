#include "ragtime/overlay/Composer.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ragtime::overlay
{

namespace
{

constexpr double PI = 3.14159265358979323846;

// The smallest and biggest an item goes, as fractions of the picture
// (SSTVAE's bounds).
constexpr double MIN_TEXT = 0.01;
constexpr double MAX_TEXT = 1.5;
constexpr double MIN_SIDE = 0.02;
constexpr double MAX_SIDE = 2.0;

double within(double v, double low, double high)
{
    return std::max(low, std::min(high, v));
}

// A point turned about a middle, counter-clockwise as seen (down is
// positive).
Point turned(Point p, Point middle, double degrees)
{
    const double c = std::cos(degrees * PI / 180.0), s = std::sin(degrees * PI / 180.0);
    const double dx = p.x - middle.x, dy = p.y - middle.y;
    return Point{middle.x + dx * c + dy * s, middle.y - dx * s + dy * c};
}

Point middleOf(const Box& box)
{
    return Point{box.middleX(), box.middleY()};
}

double angle(Point of, Point about)
{
    return std::atan2(-(of.y - about.y), of.x - about.x) * 180.0 / PI;
}

// The corners' sides, from the top left, clockwise.
constexpr double ACROSS[4] = {-1, 1, 1, -1};
constexpr double DOWN[4] = {-1, -1, 1, 1};

} // namespace

double rotationOf(const Item& item)
{
    return std::visit([](const auto& i) { return i.rotation; }, item);
}

void setRotation(Item& item, double degrees)
{
    double d = std::fmod(degrees, 360.0);
    if (d > 180.0) d -= 360.0;
    if (d <= -180.0) d += 360.0;
    std::visit([d](auto& i) { i.rotation = d; }, item);
}

Composer::Composer(std::shared_ptr<Painter> painter)
    : painter_(std::move(painter))
{
}

void Composer::setCanvas(int width, int height)
{
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    release();
}

void Composer::setLayout(Layout layout)
{
    layout_ = std::move(layout);
    picked_ = -1;
    release();
}

picture::Image Composer::paint(const picture::Image& base)
{
    return painter_->paint(base, fill(layout_, fields_));
}

void Composer::pick(int index)
{
    picked_ = index >= 0 && index < (int)layout_.items.size() ? index : -1;
    release();
}

Item* Composer::item()
{
    return picked_ < 0 ? nullptr : &layout_.items[(size_t)picked_];
}

void Composer::add(Item item)
{
    // Not right on top of another, where it would hide it.
    auto at = [](const Item& i) {
        return std::visit([](const auto& one) { return Point{one.x, one.y}; }, i);
    };
    // Towards the middle: down and across, or up and back from the far side.
    const double across = at(item).x > 0.5 ? -0.04 : 0.04;
    const double down = at(item).y > 0.5 ? -0.04 : 0.04;
    for (int tries = 0; tries < 20; tries++)
    {
        const bool hidden = std::any_of(layout_.items.begin(), layout_.items.end(), [&](const Item& other) {
            return std::hypot(at(other).x - at(item).x, at(other).y - at(item).y) < 0.01;
        });
        if (!hidden) break;
        std::visit([=](auto& one) {
            one.x += across;
            one.y += down;
        }, item);
    }
    layout_.items.push_back(std::move(item));
    pick((int)layout_.items.size() - 1);
}

void Composer::addText(const std::string& text)
{
    TextItem item;
    item.text = text;
    add(item);
}

void Composer::addBox()
{
    // Filled, so there is something to see.
    RectItem item;
    item.fillKind = "solid";
    add(item);
}

void Composer::addPicture(const std::string& source)
{
    // By the bottom right corner, to lie inside a picture of any shape.
    ImageItem item = inTheCorner();
    item.source = source;
    add(item);
}

void Composer::remove()
{
    if (picked_ < 0) return;
    layout_.items.erase(layout_.items.begin() + picked_);
    pick(-1);
}

bool Composer::canOrder(Order order) const
{
    if (picked_ < 0) return false;
    const bool up = order == Order::Front || order == Order::Up;
    return up ? picked_ + 1 < (int)layout_.items.size() : picked_ > 0;
}

bool Composer::order(Order order)
{
    if (!canOrder(order)) return false;
    const int last = (int)layout_.items.size() - 1;
    const int to = order == Order::Front ? last : order == Order::Up ? picked_ + 1 : order == Order::Down ? picked_ - 1 : 0;
    Item moving = std::move(layout_.items[(size_t)picked_]);
    layout_.items.erase(layout_.items.begin() + picked_);
    layout_.items.insert(layout_.items.begin() + to, std::move(moving));
    pick(to);
    return true;
}

Item Composer::shown(const Item& item) const
{
    Item out = item;
    if (TextItem* text = std::get_if<TextItem>(&out)) text->text = fill(text->text, fields_);
    return out;
}

Box Composer::boxAt(int index)
{
    return painter_->box(shown(layout_.items[(size_t)index]), width_, height_);
}

bool Composer::grips(double grip, Grips& out)
{
    if (picked_ < 0) return false;
    const Box box = boxAt(picked_);
    const Point middle = middleOf(box);
    const double turn = rotationOf(layout_.items[(size_t)picked_]);
    for (size_t i = 0; i < 4; i++)
        out.corners[i] = turned(Point{middle.x + ACROSS[i] * box.width / 2.0, middle.y + DOWN[i] * box.height / 2.0},
                                middle, turn);
    // Off the top edge; off the bottom one when that is outside the picture.
    const double off = box.height / 2.0 + grip * 2.0;
    const auto inside = [&](Point p) {
        return p.x >= grip / 2 && p.y >= grip / 2 && p.x <= width_ - grip / 2 && p.y <= height_ - grip / 2;
    };
    out.turn = turned(Point{middle.x, middle.y - off}, middle, turn);
    if (!inside(out.turn))
    {
        const Point below = turned(Point{middle.x, middle.y + off}, middle, turn);
        if (inside(below)) out.turn = below;
        out.turn.x = within(out.turn.x, grip / 2, std::max(grip / 2, width_ - grip / 2));
        out.turn.y = within(out.turn.y, grip / 2, std::max(grip / 2, height_ - grip / 2));
    }
    return true;
}

Composer::Hit Composer::hit(Point at, double grip)
{
    Grips g;
    if (grips(grip, g))
    {
        const auto on = [&](Point p) {
            return std::fabs(at.x - p.x) <= grip * 0.6 && std::fabs(at.y - p.y) <= grip * 0.6;
        };
        if (on(g.turn)) return Hit{Part::Turn, picked_, -1};
        // The bottom right one first: on something tiny they overlap.
        for (int i : {2, 1, 3, 0})
            if (on(g.corners[(size_t)i])) return Hit{Part::Corner, picked_, i};
    }
    // The front one first.
    for (int i = (int)layout_.items.size() - 1; i >= 0; i--)
    {
        const Box box = boxAt(i);
        const Point p = turned(at, middleOf(box), -rotationOf(layout_.items[(size_t)i]));
        if (p.x >= box.x && p.y >= box.y && p.x < box.x + box.width && p.y < box.y + box.height)
            return Hit{Part::Inside, i, -1};
    }
    return Hit();
}

void Composer::press(Point at, double grip)
{
    const Hit h = hit(at, grip);
    if (h.index != picked_) pick(h.index);
    part_ = h.part;
    corner_ = h.corner;
    from_ = at;
    if (picked_ < 0) return;
    was_ = layout_.items[(size_t)picked_];
    boxWas_ = boxAt(picked_);
}

Item Composer::sized(const Item& from, double sx, double sy)
{
    Item out = from;
    if (TextItem* text = std::get_if<TextItem>(&out))
        text->size = within(text->size * sx, MIN_TEXT, MAX_TEXT);
    else if (ImageItem* image = std::get_if<ImageItem>(&out))
        image->width = within(image->width * sx, MIN_SIDE, MAX_SIDE);
    else if (RectItem* rect = std::get_if<RectItem>(&out))
    {
        rect->width = within(rect->width * sx, MIN_SIDE, MAX_SIDE);
        rect->height = within(rect->height * sy, MIN_SIDE, MAX_SIDE);
    }
    return out;
}

void Composer::place(Point middle)
{
    const Point now = middleOf(boxAt(picked_));
    std::visit([&](auto& i) {
        // It may hang over an edge, but never where it can't be got back.
        i.x = within(i.x + (middle.x - now.x) / width_, -0.5, 1.5);
        i.y = within(i.y + (middle.y - now.y) / height_, -0.5, 1.5);
    }, layout_.items[(size_t)picked_]);
}

bool Composer::drag(Point to, bool shape)
{
    Item* picked = item();
    if (picked == nullptr || part_ == Part::Nothing) return false;
    const Point middle = middleOf(boxWas_);
    const double turnWas = rotationOf(was_);
    if (part_ == Part::Inside)
    {
        *picked = was_;
        std::visit([&](auto& i) {
            i.x = within(i.x + (to.x - from_.x) / width_, -0.5, 1.5);
            i.y = within(i.y + (to.y - from_.y) / height_, -0.5, 1.5);
        }, *picked);
        return true;
    }
    if (part_ == Part::Turn)
    {
        double now = turnWas + angle(to, middle) - angle(from_, middle);
        if (shape) now = std::round(now / 15.0) * 15.0;
        setRotation(*picked, now);
        return true;
    }
    // A corner: the one across from it stays where it is.
    const double ax = ACROSS[corner_], ay = DOWN[corner_];
    const Point fixed = turned(Point{middle.x - ax * boxWas_.width / 2.0, middle.y - ay * boxWas_.height / 2.0}, middle,
                               turnWas);
    // How far the corner has come, along the item's own sides.
    const Point moved = turned(Point{to.x - from_.x, to.y - from_.y}, Point(), -turnWas);
    const double w = std::max(1.0, boxWas_.width + ax * moved.x);
    const double h = std::max(1.0, boxWas_.height + ay * moved.y);
    double sx = w / boxWas_.width, sy = h / boxWas_.height;
    if (shape || !std::holds_alternative<RectItem>(was_))
        sx = sy = (w * boxWas_.width + h * boxWas_.height)
                  / (boxWas_.width * boxWas_.width + boxWas_.height * boxWas_.height);
    *picked = sized(was_, sx, sy);
    const Box now = boxAt(picked_);
    place(turned(Point{fixed.x + ax * now.width / 2.0, fixed.y + ay * now.height / 2.0}, fixed, turnWas));
    return true;
}

bool Composer::nudge(double dx, double dy)
{
    Item* picked = item();
    if (picked == nullptr) return false;
    std::visit([&](auto& i) {
        i.x = within(i.x + dx / width_, -0.5, 1.5);
        i.y = within(i.y + dy / height_, -0.5, 1.5);
    }, *picked);
    return true;
}

bool Composer::scale(double by)
{
    Item* picked = item();
    if (picked == nullptr) return false;
    // About its middle.
    const Point middle = middleOf(boxAt(picked_));
    *picked = sized(*picked, by, by);
    place(middle);
    return true;
}

bool Composer::turn(double degrees)
{
    Item* picked = item();
    if (picked == nullptr) return false;
    setRotation(*picked, rotationOf(*picked) + degrees);
    return true;
}

} // namespace ragtime::overlay
