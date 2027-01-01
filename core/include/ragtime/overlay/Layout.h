// What is laid over a picture before it is sent: text, boxes and smaller
// pictures, back to front. The layout only; Paint.h draws it and Composer.h
// moves it about.
//
// Ported from SSTVAE's overlay document and templates
// (https://github.com/arodland/SSTVAE, native/core/overlay/: model, template
// and share, as they stand in https://github.com/baitisj/SSTVAE at 73f1963),
// by Andrew Rodland (KC2G) with Jeff Baitis (AG7EW). SSTVAE is under the
// Artistic License 2.0; Andrew agreed to this part going into Ragtime under
// Ragtime's own licence (MIT).
//
// The JSON is SSTVAE's too, so a layout made in either program opens in the
// other. Places are fractions of the picture (0 to 1), so a layout means the
// same on a picture of any size.
#ifndef RAGTIME_OVERLAY_LAYOUT_H
#define RAGTIME_OVERLAY_LAYOUT_H

#include <map>
#include <string>
#include <variant>
#include <vector>

#include "ragtime/json/Json.h"

namespace ragtime::overlay
{

// A layout says 1; one that says more is from a later SSTVAE and is refused.
constexpr int LAYOUT_VERSION = 1;

// The picture last received, looked up as the layout is painted, so a layout
// kept as a template means next week's picture next week.
constexpr const char* LAST_RECEIVED = "last_rx";

// Text, of one line or more.
struct TextItem
{
    std::string text;
    double x = 0.03;
    double y = 0.03;
    double size = 0.08;                     // of the picture's height
    std::string color = "#ffffff";          // the letters', and a gradient's first
    std::string strokeColor = "#000000";
    double strokeWidth = 0.12;              // the outline, of the letters' size
    std::string font;                       // a font file SSTVAE named: kept, not used
    // Which point of the text x and y are: l, m or r, then a (top), m, s
    // (the first line's baseline) or b or d (bottom).
    std::string anchor = "la";
    std::string align = "left";             // between lines: left, center, right
    double lineSpacing = 0.15;              // more room between lines, of size
    double rotation = 0.0;                  // degrees, counter-clockwise
    bool bold = false;
    bool italic = false;
    bool underline = false;
    // "sans-serif", "serif", "monospace", "cursive", a family's name, or
    // empty for the window's own.
    std::string fontFamily;
    std::string fillKind = "solid";         // none (outline only), solid, gradient
    std::string fillColor2 = "#000000";     // a gradient's second colour
    double fillAngle = 0.0;
    std::string fillGradient = "linear";    // or radial
};

// A smaller picture laid on it.
struct ImageItem
{
    std::string source = LAST_RECEIVED;     // or a file
    double x = 0.68;
    double y = 0.68;
    double width = 0.28;                    // of the picture's; the height follows
    double border = 0.004;                  // of the picture's width
    std::string borderColor = "#ffffff";
    double opacity = 1.0;
    double rotation = 0.0;
    std::string anchor = "la";
};

// One in the bottom right corner, whatever the picture's shape.
ImageItem inTheCorner();

// A box, filled, outlined or both.
struct RectItem
{
    double x = 0.1;
    double y = 0.1;
    double width = 0.3;
    double height = 0.2;
    double rotation = 0.0;
    std::string anchor = "la";
    std::string fillKind = "none";          // none, solid, gradient
    std::string fillColor = "#ffffff";
    std::string fillColor2 = "#000000";
    double fillAngle = 0.0;
    std::string fillGradient = "linear";
    std::string strokeKind = "none";
    std::string strokeColor = "#ffffff";
    std::string strokeColor2 = "#000000";
    double strokeAngle = 0.0;
    std::string strokeGradient = "linear";
    double strokeWidth = 0.006;             // of the picture's width
};

using Item = std::variant<TextItem, ImageItem, RectItem>;

struct Layout
{
    std::vector<Item> items;                // the back one first
    std::string name;                       // a template's

    bool empty() const { return items.empty(); }
    // Whether anything in it is the picture last received.
    bool usesLastReceived() const;
};

// A layout as JSON, and back. Fields and items this version doesn't know are
// left out, one of the wrong type keeps its default. False, with why, if it
// isn't a layout at all.
json::Value toJson(const Layout& layout);
std::string write(const Layout& layout);
bool fromJson(const json::Value& value, Layout& out, std::string* error);
bool read(const std::string& text, Layout& out, std::string* error);

// A layout from another station or computer: the files it names are that
// computer's, so a font file is dropped and a picture becomes the one last
// received.
Layout withoutFiles(Layout layout);

//-------------------------------------------------------------------------
// Fields
//-------------------------------------------------------------------------

// {mycall}, {grid} and the rest in an item's text, filled in when the
// picture is made. The names are SSTVAE's, and {band}, a caption's. One
// given no value (or only spaces) is empty; a line of nothing but empty
// fields and the words round them is left out whole ("SNR {snr}"). Anything
// else in braces stays as typed; {{ and }} are braces. "{field Comment}", a
// box to fill in in SSTVAE, is always empty here.
using Fields = std::map<std::string, std::string>;
std::string fill(const std::string& text, const Fields& fields);
// The layout with every item's text filled in.
Layout fill(const Layout& layout, const Fields& fields);

// The fields in it that change with each contact ({theircall}, {snr},
// {utc}, {band}, {mode}), for the window to say they belong in the caption.
std::vector<std::string> contactFields(const Layout& layout);

// The words on it, on one line: "CQ D2G · de {mycall}".
std::string words(const Layout& layout);

//-------------------------------------------------------------------------
// Templates
//-------------------------------------------------------------------------

// The ones Ragtime comes with.
std::vector<Layout> builtInTemplates();
// The operator's own: every *.json in a folder that reads as a layout, by
// file name, each named (by its file, if it says no name). SSTVAE's template
// files can be dropped in beside them.
std::vector<Layout> templatesIn(const std::string& folder);
// One more, in a file named for it; one of the same file name is replaced.
bool saveTemplate(const std::string& folder, Layout layout, std::string& error);
// The file a template of that name goes in, in lower case: "My QSL!" is
// "my-qsl.json".
std::string templateFileName(const std::string& name);

} // namespace ragtime::overlay

#endif
