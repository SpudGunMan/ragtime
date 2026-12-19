// A plugin's submenu on the callsign menu (docs/PLUGINS.md, "The callsign
// menu"): the items every station gets, and extra ones for some stations,
// pushed by the plugin ahead of time so the menu never waits on it.
#ifndef RAGTIME_PLUGIN_MENU_H
#define RAGTIME_PLUGIN_MENU_H

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ragtime/json/Json.h"

namespace ragtime::plugin
{

constexpr size_t MAX_MENU_ITEMS = 12;       // at the top of the submenu, and in each one under it
constexpr size_t MAX_MENU_STATIONS = 32;    // stations with items of their own
constexpr size_t MAX_MENU_LABEL = 48;
constexpr size_t MAX_MENU_ID = 32;

struct MenuItem
{
    enum class Needs
    {
        Any,
        Broadcast,
        Session,    // only with the ragchew's partner, whose Hello lists the app
        Station,    // the globe's menu: only with a station's dot under the pointer
    };
    std::string id;
    std::string label;
    Needs needs = Needs::Any;
    std::optional<bool> check;      // a tick box, ticked or not
    std::vector<MenuItem> items;    // a submenu, one level deep
};

// Reads an items array. False, with why, on anything out of shape or
// over the limits. Only the globe's menu (menu.set_globus) has needs
// "station".
bool parseMenuItems(const json::Value& items, std::vector<MenuItem>& out, std::string& why, bool globus = false);

class PluginMenu
{
public:
    void setShared(std::vector<MenuItem> items) { shared_ = std::move(items); }
    // An empty list removes the station's own items. False when it would
    // be one station too many.
    bool setFor(const std::string& call, std::vector<MenuItem> items);

    const std::vector<MenuItem>& shared() const { return shared_; }
    // The station's own items, or none.
    const std::vector<MenuItem>& forStation(const std::string& call) const;
    bool empty() const { return shared_.empty() && perStation_.empty(); }

private:
    std::vector<MenuItem> shared_;
    std::map<std::string, std::vector<MenuItem>> perStation_;
};

} // namespace ragtime::plugin

#endif
