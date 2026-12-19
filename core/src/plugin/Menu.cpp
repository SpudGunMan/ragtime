#include "ragtime/plugin/Menu.h"

#include <utility>

namespace ragtime::plugin
{

namespace
{

bool plainText(const std::string& s)
{
    for (char c : s)
    {
        unsigned char u = (unsigned char)c;
        if (u < 0x20 || u == 0x7F) return false;
    }
    return true;
}

// The number of characters (UTF-8 lead bytes) in s.
size_t characters(const std::string& s)
{
    size_t n = 0;
    for (char c : s)
    {
        if (((unsigned char)c & 0xC0) != 0x80) n++;
    }
    return n;
}

bool parseItems(const json::Value& items, std::vector<MenuItem>& out, std::string& why, bool nested, bool globus)
{
    if (!items.isArray())
    {
        why = "items must be an array";
        return false;
    }
    if (items.items.size() > MAX_MENU_ITEMS)
    {
        why = "more than 12 items";
        return false;
    }
    std::vector<MenuItem> result;
    for (const json::Value& v : items.items)
    {
        if (!v.isObject())
        {
            why = "an item must be an object";
            return false;
        }
        MenuItem item;
        const std::string* id = v.stringAt("id");
        const std::string* label = v.stringAt("label");
        if (id == nullptr || id->empty() || id->size() > MAX_MENU_ID)
        {
            why = "an item needs an id, at most 32 characters";
            return false;
        }
        if (label == nullptr || label->empty() || characters(*label) > MAX_MENU_LABEL || !plainText(*label))
        {
            why = "an item needs a label, plain text of at most 48 characters";
            return false;
        }
        item.id = *id;
        item.label = *label;
        if (const json::Value* needs = v.member("needs"))
        {
            if (!needs->isString())
            {
                why = "needs must be a string";
                return false;
            }
            if (needs->string == "any") item.needs = MenuItem::Needs::Any;
            else if (needs->string == "broadcast") item.needs = MenuItem::Needs::Broadcast;
            else if (needs->string == "session") item.needs = MenuItem::Needs::Session;
            else if (globus && needs->string == "station") item.needs = MenuItem::Needs::Station;
            else
            {
                why = globus ? "needs must be \"any\", \"broadcast\", \"session\" or \"station\""
                             : "needs must be \"any\", \"broadcast\" or \"session\"";
                return false;
            }
        }
        if (const json::Value* check = v.member("check"))
        {
            if (!check->isBool())
            {
                why = "check must be true or false";
                return false;
            }
            item.check = check->boolean;
        }
        if (const json::Value* sub = v.member("items"))
        {
            if (nested)
            {
                why = "submenus go one level deep";
                return false;
            }
            if (!parseItems(*sub, item.items, why, true, globus)) return false;
        }
        result.push_back(std::move(item));
    }
    out = std::move(result);
    return true;
}

} // namespace

bool parseMenuItems(const json::Value& items, std::vector<MenuItem>& out, std::string& why, bool globus)
{
    return parseItems(items, out, why, false, globus);
}

bool PluginMenu::setFor(const std::string& call, std::vector<MenuItem> items)
{
    if (items.empty())
    {
        perStation_.erase(call);
        return true;
    }
    if (perStation_.count(call) == 0 && perStation_.size() >= MAX_MENU_STATIONS) return false;
    perStation_[call] = std::move(items);
    return true;
}

const std::vector<MenuItem>& PluginMenu::forStation(const std::string& call) const
{
    static const std::vector<MenuItem> none;
    auto it = perStation_.find(call);
    return it == perStation_.end() ? none : it->second;
}

} // namespace ragtime::plugin
