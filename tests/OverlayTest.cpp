// What is laid over a picture (core/src/overlay): the layout's JSON, as
// SSTVAE writes it, its fields and templates; the drawing, with letters that
// are plain blocks; and moving, sizing and turning items by hand. And the
// crop drawn by hand (core/src/picture/CropBox).

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/files/SessionFiles.h"
#include "ragtime/overlay/Composer.h"
#include "ragtime/overlay/Layout.h"
#include "ragtime/overlay/Paint.h"
#include "ragtime/picture/CropBox.h"

using namespace ragtime;
using namespace ragtime::overlay;
using picture::CropBox;
using picture::Image;
using picture::Part;
using picture::Rect;

namespace fs = std::filesystem;

namespace
{

// A font whose every letter is a solid block, half as wide as it is tall,
// filling the font's height.
class Blocks : public Letters
{
public:
    Size measure(const TextItem&, double pixels, const std::string& line) override
    {
        return Size{0.5 * pixels * (double)line.size(), 0.8 * pixels, 0.2 * pixels};
    }
    std::vector<uint8_t> draw(const TextItem& style, double pixels, const std::vector<Line>& lines, int width,
                              int height) override
    {
        drawn++;
        std::vector<uint8_t> out((size_t)width * (size_t)height);
        for (const Line& line : lines)
        {
            const double w = measure(style, pixels, line.text).width;
            for (int y = 0; y < height; y++)
                for (int x = 0; x < width; x++)
                    if (x + 0.5 >= line.x && x + 0.5 < line.x + w && y + 0.5 >= line.y && y + 0.5 < line.y + pixels)
                        out[(size_t)y * (size_t)width + (size_t)x] = 255;
        }
        return out;
    }
    int drawn = 0;
};

struct Rgb
{
    int r, g, b;
};
Rgb at(const Image& image, int x, int y)
{
    const uint8_t* p = image.row(y) + x * 3;
    return Rgb{p[0], p[1], p[2]};
}
bool is(Rgb c, int r, int g, int b, int off = 3)
{
    return std::abs(c.r - r) <= off && std::abs(c.g - g) <= off && std::abs(c.b - b) <= off;
}
bool near(double a, double b, double off = 0.01)
{
    return std::fabs(a - b) <= off;
}

// As SSTVAE's "Reply with picture" template is on disk, and a box as its
// editor leaves one.
const char* const FROM_SSTVAE = R"({
  "version": 1,
  "items": [
    {"text": "{theircall} de {mycall}\nSNR {snr}\n{field Comment}", "x": 0.03, "y": 0.03, "size": 0.08,
     "color": "#ffffff", "stroke_color": "#000000", "stroke_width": 0.12, "font": null, "anchor": "la",
     "align": "left", "line_spacing": 0.15, "rotation": 0.0, "type": "text", "bold": true, "glow": 3},
    {"source": "last_rx", "x": 0.68, "y": 0.68, "width": 0.28, "border": 0.004, "border_color": "#ffffff",
     "opacity": 1.0, "rotation": 0.0, "anchor": "la", "type": "image"},
    {"type": "sparkle", "x": 1},
    {"type": "rect", "x": 0.5, "width": "wide", "fill_kind": "gradient", "fill_color": "#ff0000",
     "fill_gradient": "radial", "stroke_width": 0.01}
  ],
  "name": "Reply with picture"
})";

void layoutJson()
{
    Layout layout;
    std::string error;
    CHECK(read(FROM_SSTVAE, layout, &error));
    CHECK_EQ(layout.name, std::string("Reply with picture"));
    CHECK_EQ(layout.items.size(), (size_t)3);   // the sparkle is left out
    const TextItem& text = std::get<TextItem>(layout.items[0]);
    CHECK(text.bold && !text.italic && text.font.empty());
    CHECK(near(text.size, 0.08) && text.anchor == "la");
    CHECK(std::get<ImageItem>(layout.items[1]).source == LAST_RECEIVED);
    CHECK(layout.usesLastReceived());
    const RectItem& rect = std::get<RectItem>(layout.items[2]);
    CHECK(near(rect.width, 0.3));               // the wrong type: its default
    CHECK(rect.fillKind == "gradient" && rect.fillGradient == "radial");

    // Written and read again, nothing is lost.
    Layout again;
    CHECK(read(write(layout), again, &error));
    CHECK_EQ(write(again), write(layout));
    // Newer fields only when they say something, as SSTVAE writes them.
    Layout plain;
    plain.items.emplace_back(TextItem());
    CHECK(write(plain).find("bold") == std::string::npos);
    CHECK(write(layout).find("\"bold\":true") != std::string::npos);

    CHECK(!read("{\"version\":2,\"items\":[]}", again, &error));
    CHECK_EQ(error, std::string("made by a later version"));
    CHECK(!read("{\"name\":3}", again, &error));
    CHECK(!read("[1]", again, &error));
    CHECK(!read("{", again, &error));

    // From elsewhere: no files of that computer's.
    ImageItem file;
    file.source = "/home/op/secret.png";
    layout.items.emplace_back(file);
    CHECK(std::get<ImageItem>(withoutFiles(layout).items[3]).source == LAST_RECEIVED);
}

void fields()
{
    const Fields f = {{"mycall", "AG7EW"}, {"grid", "CN88"}, {"snr", " "}};
    CHECK_EQ(fill("CQ de {mycall} {GRID}", f), std::string("CQ de AG7EW CN88"));
    // Nobody to call; a line of nothing but empty fields goes.
    CHECK_EQ(fill("{theircall} de {mycall}\nSNR {snr}\n{field Comment}\n73", f), std::string("de AG7EW\n73"));
    CHECK_EQ(fill("SNR {snr}", f), std::string());
    // A blank line with no field stays, and so does what isn't a field.
    CHECK_EQ(fill("a\n\n{nope} {{mycall}} {", f), std::string("a\n\n{nope} {mycall} {"));

    Layout layout;
    CHECK(read(FROM_SSTVAE, layout, nullptr));
    const std::vector<std::string> contact = contactFields(layout);
    CHECK_EQ(contact.size(), (size_t)2);
    CHECK(contact.size() == 2 && contact[0] == "{theircall}" && contact[1] == "{snr}");
    CHECK_EQ(std::get<TextItem>(fill(layout, f).items[0]).text, std::string("de AG7EW"));
    CHECK_EQ(words(fill(layout, f)), std::string("de AG7EW"));
    CHECK(contactFields(builtInTemplates()[0]).empty());
}

void templates()
{
    const fs::path dir = fs::temp_directory_path() / "ragtime-overlay-test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    const std::string folder = files::utf8FromPath(dir);
    CHECK(templatesIn(folder).empty());
    CHECK_EQ(templateFileName("My QSL card!"), std::string("my-qsl-card.json"));
    CHECK_EQ(templateFileName("../.."), std::string("template.json"));

    Layout mine = builtInTemplates()[0];
    mine.name = "My QSL card!";
    std::string error;
    CHECK(saveTemplate(folder, mine, error));
    std::ofstream(dir / "a.json") << "not one";
    std::ofstream(dir / "b.json") << "{\"items\":[{\"text\":\"hi\"}]}";
    const std::vector<Layout> found = templatesIn(folder);
    CHECK_EQ(found.size(), (size_t)2);
    CHECK(found.size() == 2 && found[0].name == "b" && found[1].name == "My QSL card!");
    fs::remove_all(dir, ec);
}

void boxes()
{
    Painter painter(std::make_shared<Blocks>());
    const Image base = Image::blank(200, 100, 3, 100);

    RectItem rect;
    rect.x = 0.1;
    rect.y = 0.2;
    rect.width = 0.5;
    rect.height = 0.4;
    rect.fillKind = "solid";
    rect.fillColor = "#f00";
    rect.strokeKind = "solid";
    rect.strokeColor = "#0000ff";
    rect.strokeWidth = 0.02;    // 4 pixels
    Layout layout;
    layout.items.emplace_back(rect);
    Image out = painter.paint(base, layout);
    CHECK(is(at(out, 19, 40), 100, 100, 100));
    CHECK(is(at(out, 20, 40), 0, 0, 255));
    CHECK(is(at(out, 23, 40), 0, 0, 255));
    CHECK(is(at(out, 24, 40), 255, 0, 0));
    CHECK(is(at(out, 119, 59), 0, 0, 255));
    CHECK(is(at(out, 120, 40), 100, 100, 100));
    CHECK(is(at(out, 60, 60), 100, 100, 100));

    // A quarter turn about its middle (70, 40): 40 across, 100 down.
    rect.rotation = 90;
    layout.items[0] = rect;
    out = painter.paint(base, layout);
    CHECK(is(at(out, 30, 40), 100, 100, 100));
    CHECK(is(at(out, 70, 80), 255, 0, 0));

    // Left to right from black to white, then a quarter turn of it: bottom
    // to top.
    rect.rotation = 0;
    rect.strokeKind = "none";
    rect.fillKind = "gradient";
    rect.fillColor = "#000000";
    rect.fillColor2 = "#ffffff";
    layout.items[0] = rect;
    out = painter.paint(base, layout);
    CHECK(at(out, 22, 40).r < 12 && at(out, 117, 40).r > 243 && std::abs(at(out, 70, 40).r - 128) < 4);
    rect.fillAngle = 90;
    layout.items[0] = rect;
    out = painter.paint(base, layout);
    CHECK(at(out, 70, 58).r < 12 && at(out, 70, 21).r > 243);
    rect.fillGradient = "radial";
    layout.items[0] = rect;
    out = painter.paint(base, layout);
    CHECK(at(out, 70, 40).r < 8 && at(out, 20, 20).r > 245 && at(out, 70, 21).r < 110);

    // On a grey picture, in colour; and with nothing on it, as it was.
    rect.fillKind = "solid";
    rect.fillColor = "#00ff00";
    layout.items[0] = rect;
    out = painter.paint(Image::blank(200, 100, 1, 50), layout);
    CHECK_EQ(out.channels, 3);
    CHECK(is(at(out, 70, 40), 0, 255, 0) && is(at(out, 5, 5), 50, 50, 50));
    CHECK_EQ(painter.paint(Image::blank(20, 10, 1), Layout()).channels, 1);

    Colour c;
    CHECK(parseColour("#1a2B3c", c) && c.r == 0x1a && c.g == 0x2b && c.b == 0x3c);
    CHECK(!parseColour("red", c) && !parseColour("#12345g", c) && !parseColour("", c));
}

void letters()
{
    auto blocks = std::make_shared<Blocks>();
    Painter painter(blocks);
    const Image base = Image::blank(200, 100, 3, 100);

    // Two lines of 20 pixel letters, outlined by 2.
    TextItem text;
    text.text = "ABCD\nA";
    text.x = 0.1;
    text.y = 0.1;
    text.size = 0.2;
    text.strokeWidth = 0.1;
    text.lineSpacing = 0.5;
    text.color = "#ff0000";
    const Box box = painter.box(text, 200, 100);
    CHECK(near(box.x, 18) && near(box.y, 8) && near(box.width, 44) && near(box.height, 54));
    Layout layout;
    layout.items.emplace_back(text);
    Image out = painter.paint(base, layout);
    CHECK(is(at(out, 21, 11), 255, 0, 0));
    CHECK(is(at(out, 58, 28), 255, 0, 0));
    CHECK(is(at(out, 19, 20), 0, 0, 0));        // the outline
    CHECK(is(at(out, 16, 20), 100, 100, 100));
    CHECK(is(at(out, 40, 50), 100, 100, 100));  // right of the short line
    CHECK(is(at(out, 22, 50), 255, 0, 0));
    CHECK(is(at(out, 18, 8), 100, 100, 100, 60)); // its corners are round

    // The short line to the right.
    text.align = "right";
    layout.items[0] = text;
    out = painter.paint(base, layout);
    CHECK(is(at(out, 22, 50), 100, 100, 100) && is(at(out, 58, 50), 255, 0, 0));

    // Outline only: clear inside.
    text.fillKind = "none";
    layout.items[0] = text;
    out = painter.paint(base, layout);
    CHECK(is(at(out, 40, 20), 100, 100, 100) && is(at(out, 19, 20), 0, 0, 0));

    // Moved, turned and recoloured, its letters aren't drawn again.
    text.fillKind = "solid";
    layout.items[0] = text;
    painter.paint(base, layout);
    const int drawn = blocks->drawn;
    text.x = 0.3;
    text.rotation = 30;
    text.color = "#00ff00";
    layout.items[0] = text;
    out = painter.paint(base, layout);
    CHECK_EQ(blocks->drawn, drawn);
    text.size = 0.3;
    layout.items[0] = text;
    painter.paint(base, layout);
    CHECK_EQ(blocks->drawn, drawn + 1);

    // By its middle, its bottom, its baseline.
    TextItem one;
    one.text = "AB";
    one.size = 0.2;
    one.strokeWidth = 0;
    one.x = one.y = 0.5;
    one.anchor = "mm";
    Box b = painter.box(one, 200, 100);
    CHECK(near(b.middleX(), 100) && near(b.middleY(), 50) && near(b.width, 20) && near(b.height, 20));
    one.anchor = "rb";
    b = painter.box(one, 200, 100);
    CHECK(near(b.x + b.width, 100) && near(b.y + b.height, 50));
    one.anchor = "ls";
    b = painter.box(one, 200, 100);
    CHECK(near(b.x, 100) && near(b.y, 50 - 16));
    // The line under it, inside its box.
    one.anchor = "la";
    one.underline = true;
    one.text = "  ";
    b = painter.box(one, 200, 100);
    CHECK(b.height >= 20);
    // Nothing typed yet: a box to hold on to, and nothing painted.
    one.text = "";
    CHECK(painter.box(one, 200, 100).width >= 1);
    layout.items[0] = one;
    CHECK(painter.paint(base, layout).pixels == base.pixels);
}

void insets()
{
    auto small = std::make_shared<Image>(Image::blank(40, 20, 3));
    for (int y = 0; y < 20; y++)
        for (int x = 0; x < 40; x++) small->row(y)[x * 3 + (x < 20 ? 0 : 2)] = 255;
    Painter painter(std::make_shared<Blocks>(), [&](const std::string& source) {
        return source == "a.png" ? std::shared_ptr<const Image>(small) : nullptr;
    });
    const Image base = Image::blank(200, 100, 3, 100);
    ImageItem image;
    image.source = "a.png";
    image.x = 0.1;
    image.y = 0.1;
    image.width = 0.2;          // its own size
    image.border = 0.01;        // 2 pixels
    Layout layout;
    layout.items.emplace_back(image);
    const Box box = painter.box(image, 200, 100);
    CHECK(near(box.x, 20) && near(box.y, 10) && near(box.width, 44) && near(box.height, 24));
    Image out = painter.paint(base, layout);
    CHECK(is(at(out, 20, 20), 255, 255, 255, 0));
    CHECK(is(at(out, 22, 20), 255, 0, 0, 0) && is(at(out, 41, 20), 255, 0, 0, 0));
    CHECK(is(at(out, 42, 20), 0, 0, 255, 0) && is(at(out, 61, 20), 0, 0, 255, 0));
    image.opacity = 0.5;
    layout.items[0] = image;
    CHECK(is(at(painter.paint(base, layout), 30, 20), 178, 50, 50));
    // One that is gone is left out, with a 4 to 3 box to hold on to.
    image.source = "gone.png";
    layout.items[0] = image;
    CHECK(painter.paint(base, layout).pixels == base.pixels);
    CHECK(near(painter.box(image, 200, 100).height, 34));
}

Composer composer(std::shared_ptr<Blocks> blocks = std::make_shared<Blocks>())
{
    Composer c(std::make_shared<Painter>(blocks));
    c.setCanvas(200, 100);
    return c;
}

void byHand()
{
    Composer c = composer();
    c.addBox();                 // 20, 10 to 80, 30
    c.addBox();
    CHECK(near(c.itemAs<RectItem>()->x, 0.14));     // not hidden under the last
    c.remove();
    CHECK_EQ(c.picked(), -1);
    CHECK_EQ(c.layout().items.size(), (size_t)1);

    // A press picks; the drag moves it; beside everything unpicks.
    const double grip = 8;
    c.press({50, 20}, grip);
    CHECK_EQ(c.picked(), 0);
    CHECK(c.drag({70, 30}, false));
    CHECK(near(c.itemAs<RectItem>()->x, 0.2) && near(c.itemAs<RectItem>()->y, 0.2));
    c.release();
    CHECK(!c.drag({0, 0}, false));
    // Never out of reach.
    c.press({70, 30}, grip);
    c.drag({5000, -5000}, false);
    CHECK(near(c.itemAs<RectItem>()->x, 1.5) && near(c.itemAs<RectItem>()->y, -0.5));
    c.drag({70, 30}, false);
    c.release();

    // It is at 40, 20 to 100, 40. Its bottom right corner, each way its own.
    CHECK(c.hit({100, 40}, grip).part == Composer::Part::Corner);
    c.press({100, 40}, grip);
    c.drag({130, 60}, false);
    CHECK(near(c.itemAs<RectItem>()->width, 0.45) && near(c.itemAs<RectItem>()->height, 0.4));
    CHECK(near(c.itemAs<RectItem>()->x, 0.2) && near(c.itemAs<RectItem>()->y, 0.2));
    // With its shape kept.
    c.drag({160, 40}, true);
    CHECK(near(c.itemAs<RectItem>()->width / c.itemAs<RectItem>()->height, 1.5, 0.05));
    c.drag({100, 40}, false);
    c.release();
    // The top left one: the bottom right stays.
    c.press({40, 20}, grip);
    c.drag({60, 30}, false);
    CHECK(near(c.itemAs<RectItem>()->x, 0.3) && near(c.itemAs<RectItem>()->y, 0.3));
    CHECK(near(c.itemAs<RectItem>()->width, 0.2) && near(c.itemAs<RectItem>()->height, 0.1));
    c.release();

    c.press({199, 99}, grip);
    CHECK_EQ(c.picked(), -1);

    // The front one is picked, and order moves it.
    c.addText("AB");
    c.addBox();
    CHECK_EQ(c.picked(), 2);
    CHECK(!c.canOrder(Composer::Order::Front) && !c.order(Composer::Order::Up));
    CHECK(c.order(Composer::Order::Back));
    CHECK_EQ(c.picked(), 0);
    CHECK(c.order(Composer::Order::Up));
    CHECK_EQ(c.picked(), 1);
    CHECK(c.itemAs<RectItem>() != nullptr);
    CHECK(c.order(Composer::Order::Front));
    CHECK(c.itemAs<RectItem>() != nullptr && c.itemAs<TextItem>() == nullptr);
}

void turning()
{
    Composer c = composer();
    RectItem rect;              // 60, 40 to 140, 60: its middle the picture's
    rect.x = 0.3;
    rect.y = 0.4;
    rect.width = 0.4;
    rect.height = 0.2;
    c.add(rect);
    const double grip = 8;
    Composer::Grips g;
    CHECK(c.grips(grip, g));
    CHECK(near(g.turn.x, 100) && near(g.turn.y, 24));
    CHECK(c.hit(g.turn, grip).part == Composer::Part::Turn);
    // From above it to its left is a quarter turn counter-clockwise.
    c.press(g.turn, grip);
    c.drag({74, 50}, false);
    CHECK(near(rotationOf(*c.item()), 90));
    c.drag({76, 45}, true);     // about 79 degrees: to the nearest 15
    CHECK(near(rotationOf(*c.item()), 75));
    c.drag({74, 50}, false);
    c.release();
    // Hit as it lies, and its grips turn with it.
    CHECK(c.hit({100, 85}, grip).part == Composer::Part::Inside);
    CHECK(c.hit({62, 50}, grip).part == Composer::Part::Nothing);
    CHECK(c.grips(grip, g));
    CHECK(near(g.corners[0].x, 90) && near(g.corners[0].y, 90));    // its top left, now bottom left
    // Dragged by that corner, the one across from it stays.
    c.press(g.corners[0], grip);
    c.drag({90, 70}, false);
    Composer::Grips after;
    CHECK(c.grips(grip, after));
    CHECK(near(after.corners[2].x, g.corners[2].x) && near(after.corners[2].y, g.corners[2].y));
    CHECK(near(c.itemAs<RectItem>()->width, 0.3) && near(c.itemAs<RectItem>()->height, 0.2));
    c.release();

    setRotation(*c.item(), 190);
    CHECK(near(rotationOf(*c.item()), -170));
    CHECK(c.turn(-15) && near(rotationOf(*c.item()), 175));
    CHECK(c.nudge(2, -1));
    c.pick(-1);
    CHECK(!c.turn(1) && !c.nudge(1, 1) && !c.scale(2));
    CHECK(!c.grips(grip, g));
}

void textByHand()
{
    Composer c = composer();
    c.addText("{mycall}");
    c.setFields({{"mycall", "ABCD"}});
    TextItem* text = c.itemAs<TextItem>();
    text->strokeWidth = 0;
    text->size = 0.2;           // 40 by 20
    text->anchor = "mm";
    text->x = text->y = 0.5;
    // Measured as filled in, kept as typed.
    Composer::Grips g;
    CHECK(c.grips(4, g));
    CHECK(near(g.corners[2].x - g.corners[0].x, 40));
    c.press(g.corners[2], 4);
    c.drag({g.corners[2].x + 40, g.corners[2].y + 20}, false);
    CHECK(near(c.itemAs<TextItem>()->size, 0.4));
    Composer::Grips after;
    c.grips(4, after);
    CHECK(near(after.corners[0].x, g.corners[0].x) && near(after.corners[0].y, g.corners[0].y));
    c.release();
    CHECK_EQ(c.itemAs<TextItem>()->text, std::string("{mycall}"));
    // Bigger about its middle.
    c.scale(0.5);
    c.grips(4, after);
    CHECK(near((after.corners[0].x + after.corners[2].x) / 2, (g.corners[0].x + 80 + g.corners[0].x) / 2));
    CHECK(c.scale(0.0001) && near(c.itemAs<TextItem>()->size, 0.01, 1e-9));
}

void crops()
{
    CropBox crop(400, 200);
    CHECK(crop.whole());
    // The right edge in, then the whole box moved, never outside.
    crop.press(398, 100, 6);
    CHECK(crop.drag(298, 100));
    CHECK(crop.rect() == (Rect{0, 0, 300, 200}));
    crop.release();
    crop.press(150, 100, 6);
    crop.drag(900, 100);
    CHECK(crop.rect() == (Rect{100, 0, 300, 200}));
    crop.release();
    CHECK(!crop.drag(0, 0));
    // A corner past the other leaves the least there can be.
    crop.press(100, 0, 6);
    crop.drag(900, 900);
    CHECK(crop.rect() == (Rect{384, 184, 16, 16}));
    crop.release();

    // Square, kept so by any edge.
    crop.set(Rect{0, 0, 400, 200});
    crop.setShape(1.0);
    CHECK(crop.rect() == (Rect{100, 0, 200, 200}));
    crop.press(100, 100, 6);
    crop.drag(150, 100);
    CHECK(crop.rect() == (Rect{150, 25, 150, 150}));
    crop.drag(-500, 100);
    CHECK_EQ(crop.rect().width, crop.rect().height);
    crop.release();
    crop.zoom(0.5);
    CHECK(near(crop.rect().width, 100, 1) && crop.rect().width == crop.rect().height);
    crop.zoom(100);
    CHECK(crop.rect().height == 200 && crop.rect().width == 200);
    crop.zoom(0.00001);
    CHECK_EQ(crop.rect().width, CropBox::MIN_PIXELS);
    // A box of another shape lets go of it.
    crop.set(Rect{10, 10, 100, 50});
    CHECK(near(crop.shape(), 0.0) && crop.rect() == (Rect{10, 10, 100, 50}));

    CHECK(!crop.at(300, 150, 6).held);
    CHECK(crop.at(60, 35, 6).held && crop.at(60, 35, 6).across == 0);
    CHECK(crop.at(10, 60, 6).across == -1 && crop.at(10, 60, 6).down == 1);

    // As fractions, on the picture at another size.
    const Part part = partFrom(Rect{100, 50, 200, 100}, 400, 200);
    CHECK(partOf(part, 200, 100) == (Rect{50, 25, 100, 50}));
    CHECK(Part().whole() && !part.whole());
    CHECK(partOf(Part{0.999, 2.0, 5.0, 0.0}, 10, 10) == (Rect{9, 9, 1, 1}));

    CropBox tiny(5, 300);       // narrower than the least
    tiny.zoom(0.5);
    tiny.press(2, 299, 6);
    tiny.drag(2, 100);
    CHECK_EQ(tiny.rect().width, 5);
}

} // namespace

int main()
{
    layoutJson();
    fields();
    templates();
    boxes();
    letters();
    insets();
    byHand();
    turning();
    textByHand();
    crops();
    return ragtime_test::finish();
}
