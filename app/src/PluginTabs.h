// Plugin tabs (docs/PLUGINS.md, "Tabs"): the tabs plugins open after
// Ragtime's own, each with the controls its plugin describes (a toolbar,
// a side column, a bottom row and a status line, as standard widgets) and
// a canvas the plugin paints. Ragtime draws no game or board of its own:
// when a layer of the canvas needs drawing it calls the plugin's paint
// callback through its plugin::Link and replays the drawing that comes
// back. The mouse and keys on the canvas go to the plugin, which works
// out what they meant. Forms and popup menus the plugin asks for are
// shown here too.
#ifndef RAGTIME_APP_PLUGIN_TABS_H
#define RAGTIME_APP_PLUGIN_TABS_H

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <wx/bitmap.h>
#include <wx/image.h>
#include <wx/timer.h>
#include <wx/weakref.h>
#include <wx/window.h>

#include "ragtime/plugin/Link.h"
#include "ragtime/plugin/Tab.h"

class TabBook;
class wxGraphicsContext;
class PluginTab;

class PluginTabs
{
public:
    // linkOf finds a plugin's Link by its id (null when it isn't running);
    // nameOf its name for the tab's tooltip.
    PluginTabs(TabBook* book, std::function<ragtime::plugin::Link*(const std::string& plugin)> linkOf);
    ~PluginTabs();

    // The theme as plugins are told it: light or dark, and its colours.
    static ragtime::plugin::Theme theme();

    // From the plugin's Link (PluginHost passes them on, with its id).
    void changed(const std::string& plugin, const std::string& tab, const ragtime::plugin::TabLayout& layout,
                 bool opened, bool focus);
    void gone(const std::string& plugin, const std::string& tab);
    void refresh(const std::string& plugin, const std::string& tab, const std::vector<std::string>& layers);
    void painted(const std::string& plugin, const std::string& tab, const std::string& layer,
                 std::vector<ragtime::plugin::PaintOp> ops);
    std::string image(const std::string& plugin, const std::string& id, const std::vector<uint8_t>& png);
    void ask(const std::string& plugin, uint64_t token, const std::string& tab, const ragtime::plugin::Form& form);
    void popup(const std::string& plugin, uint64_t token, const std::string& tab,
               const std::vector<ragtime::plugin::PopupItem>& items);
    void bell();
    std::vector<std::pair<double, double>> measure(const ragtime::plugin::FontSpec& font,
                                                   const std::vector<std::string>& texts);

    // A card's picture (docs/PLUGINS.md, "Cards in chat"), painted at
    // `scale` pixels a unit, with the plugin's pictures for its image ops.
    wxImage paintCard(const std::string& plugin, const ragtime::plugin::Card& card, double scale) const;

    // A drawing of a plugin's replayed on gc, with its pictures for its
    // image ops: a painted layer of Globus's (docs/PLUGINS.md, "Painted
    // layers").
    void replayOn(wxGraphicsContext& gc, const std::string& plugin,
                  const std::vector<ragtime::plugin::PaintOp>& ops) const;

    // The plugin stopped: its tabs, forms and pictures go.
    void pluginGone(const std::string& plugin);
    // Any plugin tab is open: PluginHost reads plugins' output often then.
    bool any() const { return !tabs_.empty(); }
    // Shows the first tab of this plugin's, if it has one open.
    bool show(const std::string& plugin);

    // For PluginTab.
    ragtime::plugin::Link* link(const std::string& plugin) const { return linkOf_(plugin); }
    const wxBitmap* bitmap(const std::string& plugin, const std::string& id) const;
    void closedByOperator(PluginTab* tab);
    // The [x] on a tab of the book: a plugin tab's, if it is one.
    void closedByOperator(wxWindow* page);

private:
    using Key = std::pair<std::string, std::string>;   // plugin, tab
    PluginTab* find(const std::string& plugin, const std::string& tab) const;
    void remove(const Key& key);

    // A popup menu a plugin asked for, waiting for the mouse button to be
    // let go.
    struct PendingPopup
    {
        std::string plugin;
        uint64_t token = 0;
        std::vector<ragtime::plugin::PopupItem> items;
        wxWeakRef<wxWindow> over;
    };
    static constexpr int POPUP_TICK_MS = 15;
    void openPopupWhenReleased();
    void showPopup(const PendingPopup& popup);

    TabBook* book_;
    std::function<ragtime::plugin::Link*(const std::string&)> linkOf_;
    std::map<Key, PluginTab*> tabs_;
    std::map<std::string, std::map<std::string, wxBitmap>> images_;
    std::map<std::string, std::vector<wxWindow*>> dialogs_;     // forms up, by plugin
    std::deque<PendingPopup> popups_;
    wxTimer popupTimer_;
    int popupTicksUp_ = 0;      // ticks in a row with no button down
};

#endif
