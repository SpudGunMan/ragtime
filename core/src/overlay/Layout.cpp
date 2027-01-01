// From SSTVAE's native/core/overlay/: see Layout.h.

#include "ragtime/overlay/Layout.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "ragtime/Translate.h"
#include "ragtime/files/SessionFiles.h"
#include "ragtime/text/Case.h"

namespace fs = std::filesystem;

namespace ragtime::overlay
{

namespace
{

// Reads an item's members: one missing, null or of another type leaves what
// is there.
struct Reader
{
    const json::Value& from;

    void operator()(const char* key, std::string& to) const
    {
        if (const std::string* s = from.stringAt(key)) to = *s;
    }
    void operator()(const char* key, double& to) const
    {
        std::optional<double> n = from.numberAt(key);
        if (n && std::isfinite(*n)) to = *n;
    }
    void operator()(const char* key, bool& to) const
    {
        if (std::optional<bool> b = from.boolAt(key)) to = *b;
    }
};

// Writes one, leaving out what an older SSTVAE wouldn't know unless it says
// something (is not its default).
struct Writer
{
    json::Value& to;

    template <typename T>
    void operator()(const char* key, const T& value) const
    {
        to.set(key, json::Value::of(value));
    }
    template <typename T>
    void unless(const char* key, const T& value, const T& fallback) const
    {
        if (value != fallback) to.set(key, json::Value::of(value));
    }
};

TextItem readText(const json::Value& v)
{
    const Reader get{v};
    TextItem t;
    get("text", t.text);
    get("x", t.x);
    get("y", t.y);
    get("size", t.size);
    get("color", t.color);
    get("stroke_color", t.strokeColor);
    get("stroke_width", t.strokeWidth);
    get("font", t.font);
    get("anchor", t.anchor);
    get("align", t.align);
    get("line_spacing", t.lineSpacing);
    get("rotation", t.rotation);
    get("bold", t.bold);
    get("italic", t.italic);
    get("underline", t.underline);
    get("font_family", t.fontFamily);
    get("fill_kind", t.fillKind);
    get("fill_color2", t.fillColor2);
    get("fill_angle", t.fillAngle);
    get("fill_gradient", t.fillGradient);
    return t;
}

ImageItem readImage(const json::Value& v)
{
    const Reader get{v};
    ImageItem i;
    get("source", i.source);
    get("x", i.x);
    get("y", i.y);
    get("width", i.width);
    get("border", i.border);
    get("border_color", i.borderColor);
    get("opacity", i.opacity);
    get("rotation", i.rotation);
    get("anchor", i.anchor);
    return i;
}

RectItem readRect(const json::Value& v)
{
    const Reader get{v};
    RectItem r;
    get("x", r.x);
    get("y", r.y);
    get("width", r.width);
    get("height", r.height);
    get("rotation", r.rotation);
    get("anchor", r.anchor);
    get("fill_kind", r.fillKind);
    get("fill_color", r.fillColor);
    get("fill_color2", r.fillColor2);
    get("fill_angle", r.fillAngle);
    get("fill_gradient", r.fillGradient);
    get("stroke_kind", r.strokeKind);
    get("stroke_color", r.strokeColor);
    get("stroke_color2", r.strokeColor2);
    get("stroke_angle", r.strokeAngle);
    get("stroke_gradient", r.strokeGradient);
    get("stroke_width", r.strokeWidth);
    return r;
}

json::Value itemJson(const TextItem& t)
{
    json::Value v = json::Value::object();
    const Writer put{v};
    const TextItem plain;
    put("type", "text");
    put("text", t.text);
    put("x", t.x);
    put("y", t.y);
    put("size", t.size);
    put("color", t.color);
    put("stroke_color", t.strokeColor);
    put("stroke_width", t.strokeWidth);
    put.unless("font", t.font, plain.font);
    put("anchor", t.anchor);
    put("align", t.align);
    put("line_spacing", t.lineSpacing);
    put("rotation", t.rotation);
    put.unless("bold", t.bold, plain.bold);
    put.unless("italic", t.italic, plain.italic);
    put.unless("underline", t.underline, plain.underline);
    put.unless("font_family", t.fontFamily, plain.fontFamily);
    put.unless("fill_kind", t.fillKind, plain.fillKind);
    put.unless("fill_color2", t.fillColor2, plain.fillColor2);
    put.unless("fill_angle", t.fillAngle, plain.fillAngle);
    put.unless("fill_gradient", t.fillGradient, plain.fillGradient);
    return v;
}

json::Value itemJson(const ImageItem& i)
{
    json::Value v = json::Value::object();
    const Writer put{v};
    put("type", "image");
    put("source", i.source);
    put("x", i.x);
    put("y", i.y);
    put("width", i.width);
    put("border", i.border);
    put("border_color", i.borderColor);
    put("opacity", i.opacity);
    put("rotation", i.rotation);
    put("anchor", i.anchor);
    return v;
}

json::Value itemJson(const RectItem& r)
{
    json::Value v = json::Value::object();
    const Writer put{v};
    const RectItem plain;
    put("type", "rect");
    put("x", r.x);
    put("y", r.y);
    put("width", r.width);
    put("height", r.height);
    put("rotation", r.rotation);
    put("anchor", r.anchor);
    put("fill_kind", r.fillKind);
    put("fill_color", r.fillColor);
    put("fill_color2", r.fillColor2);
    put("fill_angle", r.fillAngle);
    put.unless("fill_gradient", r.fillGradient, plain.fillGradient);
    put("stroke_kind", r.strokeKind);
    put("stroke_color", r.strokeColor);
    put("stroke_color2", r.strokeColor2);
    put("stroke_angle", r.strokeAngle);
    put.unless("stroke_gradient", r.strokeGradient, plain.strokeGradient);
    put("stroke_width", r.strokeWidth);
    return v;
}

bool space(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

std::string trimmed(const std::string& s)
{
    size_t from = 0, to = s.size();
    while (from < to && space(s[from])) from++;
    while (to > from && space(s[to - 1])) to--;
    return s.substr(from, to - from);
}

std::vector<std::string> linesOf(const std::string& text)
{
    std::vector<std::string> out(1);
    for (char c : text)
    {
        if (c == '\n')
            out.emplace_back();
        else
            out.back() += c;
    }
    return out;
}

// The fields a picture may hold filled when it is made, then those that
// change with each contact.
const char* const MADE_FIELDS[] = {"mycall", "grid", "name", "date"};
const char* const CONTACT_FIELDS[] = {"theircall", "snr", "utc", "band", "mode"};

// What is between braces, as a field's name; "" if it isn't one. SSTVAE's
// box to fill in comes back as "field".
std::string fieldName(const std::string& inside)
{
    const std::string key = text::lower(inside);
    for (const char* f : MADE_FIELDS)
        if (key == f) return key;
    for (const char* f : CONTACT_FIELDS)
        if (key == f) return key;
    if (key.size() > 6 && key.compare(0, 5, "field") == 0 && space(key[5]) && !trimmed(key.substr(6)).empty())
        return "field";
    return std::string();
}

// One line: what(literal text) and field(name) for its parts, in order.
template <typename Words, typename Field>
void eachPart(const std::string& line, Words words, Field field)
{
    for (size_t i = 0; i < line.size();)
    {
        const char c = line[i];
        if ((c == '{' || c == '}') && i + 1 < line.size() && line[i + 1] == c)
        {
            words(std::string(1, c));
            i += 2;
            continue;
        }
        if (c == '{')
        {
            const size_t close = line.find('}', i + 1);
            const std::string name = close == std::string::npos ? std::string()
                                                                : fieldName(line.substr(i + 1, close - i - 1));
            if (!name.empty())
            {
                field(name);
                i = close + 1;
                continue;
            }
        }
        words(std::string(1, c));
        i++;
    }
}

} // namespace

bool Layout::usesLastReceived() const
{
    for (const Item& item : items)
    {
        const ImageItem* image = std::get_if<ImageItem>(&item);
        if (image != nullptr && image->source == LAST_RECEIVED) return true;
    }
    return false;
}

json::Value toJson(const Layout& layout)
{
    json::Value v = json::Value::object();
    v.set("version", json::Value::of(LAYOUT_VERSION));
    if (!layout.name.empty()) v.set("name", json::Value::of(layout.name));
    json::Value items = json::Value::array();
    for (const Item& item : layout.items)
        items.push(std::visit([](const auto& i) { return itemJson(i); }, item));
    v.set("items", std::move(items));
    return v;
}

std::string write(const Layout& layout)
{
    return json::write(toJson(layout));
}

bool fromJson(const json::Value& value, Layout& out, std::string* error)
{
    auto fail = [error](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (!value.isObject()) return fail("not a layout");
    if (value.numberAt("version").value_or(LAYOUT_VERSION) > LAYOUT_VERSION)
        return fail("made by a later version");
    const json::Value* items = value.member("items");
    if (items != nullptr && !items->isNull() && !items->isArray()) return fail("not a layout");
    const std::string* name = value.stringAt("name");
    if (items == nullptr && name == nullptr) return fail("not a layout");

    Layout layout;
    if (name != nullptr) layout.name = *name;
    if (items != nullptr)
    {
        for (const json::Value& item : items->items)
        {
            if (!item.isObject()) continue;
            const std::string* type = item.stringAt("type");
            if (type == nullptr || *type == "text")
                layout.items.emplace_back(readText(item));
            else if (*type == "image")
                layout.items.emplace_back(readImage(item));
            else if (*type == "rect")
                layout.items.emplace_back(readRect(item));
        }
    }
    out = std::move(layout);
    return true;
}

bool read(const std::string& text, Layout& out, std::string* error)
{
    json::Value v;
    if (!json::parse(text, v, error)) return false;
    return fromJson(v, out, error);
}

Layout withoutFiles(Layout layout)
{
    for (Item& item : layout.items)
    {
        if (TextItem* text = std::get_if<TextItem>(&item)) text->font.clear();
        if (ImageItem* image = std::get_if<ImageItem>(&item)) image->source = LAST_RECEIVED;
    }
    return layout;
}

std::string fill(const std::string& text, const Fields& fields)
{
    std::string out;
    bool first = true;
    for (const std::string& line : linesOf(text))
    {
        std::string filled;
        bool holes = false, any = false;
        eachPart(
            line, [&](const std::string& words) { filled += words; },
            [&](const std::string& name) {
                holes = true;
                auto it = fields.find(name);
                if (it == fields.end() || trimmed(it->second).empty()) return;
                any = true;
                filled += it->second;
            });
        if (holes && !any) continue;
        if (!first) out += '\n';
        first = false;
        // "{theircall} de {mycall}" with nobody to call is "de AG7EW".
        out += holes ? trimmed(filled) : filled;
    }
    return out;
}

Layout fill(const Layout& layout, const Fields& fields)
{
    Layout out = layout;
    for (Item& item : out.items)
        if (TextItem* text = std::get_if<TextItem>(&item)) text->text = fill(text->text, fields);
    return out;
}

std::vector<std::string> contactFields(const Layout& layout)
{
    std::vector<std::string> out;
    for (const Item& item : layout.items)
    {
        const TextItem* text = std::get_if<TextItem>(&item);
        if (text == nullptr) continue;
        for (const std::string& line : linesOf(text->text))
        {
            eachPart(
                line, [](const std::string&) {},
                [&](const std::string& name) {
                    const bool contact = std::find(std::begin(CONTACT_FIELDS), std::end(CONTACT_FIELDS), name)
                                         != std::end(CONTACT_FIELDS);
                    const std::string shown = "{" + name + "}";
                    if (contact && std::find(out.begin(), out.end(), shown) == out.end()) out.push_back(shown);
                });
        }
    }
    return out;
}

std::string words(const Layout& layout)
{
    std::string out;
    for (const Item& item : layout.items)
    {
        const TextItem* text = std::get_if<TextItem>(&item);
        if (text == nullptr) continue;
        for (const std::string& line : linesOf(text->text))
        {
            const std::string plain = trimmed(line);
            if (plain.empty()) continue;
            if (!out.empty()) out += " \xc2\xb7 ";
            out += plain;
        }
    }
    return out;
}

ImageItem inTheCorner()
{
    ImageItem item;
    item.x = 0.96;
    item.y = 0.96;
    item.anchor = "rb";
    return item;
}

std::vector<Layout> builtInTemplates()
{
    // SSTVAE's CQ and Reply with picture, less what a Send keeps for its
    // caption, and a callsign along the bottom.
    Layout cq;
    cq.name = RT_N_("CQ");
    TextItem call;
    call.text = "CQ D2G\nde {mycall}\n{grid}";
    call.size = 0.1;
    cq.items.emplace_back(call);

    Layout bottom;
    bottom.name = RT_N_("Callsign");
    TextItem line;
    line.text = "{mycall} \xc2\xb7 {grid}";
    line.x = 0.5;
    line.y = 0.97;
    line.anchor = "mb";
    line.align = "center";
    line.bold = true;
    bottom.items.emplace_back(line);

    Layout back;
    back.name = RT_N_("Picture back");
    TextItem de;
    de.text = "de {mycall}";
    back.items.emplace_back(de);
    back.items.emplace_back(inTheCorner());
    return {cq, bottom, back};
}

std::string templateFileName(const std::string& name)
{
    std::string out;
    for (char ch : text::lower(name))
    {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))
            out += ch;
        else if (!out.empty() && out.back() != '-')
            out += '-';
        if (out.size() >= 60) break;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return (out.empty() ? std::string("template") : out) + ".json";
}

std::vector<Layout> templatesIn(const std::string& folder)
{
    std::vector<fs::path> found;
    std::error_code ec;
    for (fs::directory_iterator it(files::pathFromUtf8(folder), ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".json") found.push_back(it->path());
    std::sort(found.begin(), found.end());
    std::vector<Layout> out;
    for (const fs::path& path : found)
    {
        std::ifstream in(path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Layout layout;
        if (!read(text, layout, nullptr)) continue;
        if (layout.name.empty()) layout.name = files::utf8FromPath(path.stem());
        out.push_back(std::move(layout));
    }
    return out;
}

bool saveTemplate(const std::string& folder, Layout layout, std::string& error)
{
    std::error_code ec;
    const fs::path dir = files::pathFromUtf8(folder);
    fs::create_directories(dir, ec);
    const fs::path file = dir / files::pathFromUtf8(templateFileName(layout.name));
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << write(layout) << "\n";
    out.close();
    if (!out)
    {
        error = "can't write " + files::utf8FromPath(file);
        return false;
    }
    return true;
}

} // namespace ragtime::overlay
