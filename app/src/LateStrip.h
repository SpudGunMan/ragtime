#ifndef RAGTIME_LATE_STRIP_H
#define RAGTIME_LATE_STRIP_H

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <wx/panel.h>

class wxButton;
class wxStaticText;

// The note under the Broadcast tab's lines when a message came late (by
// repair, say) and went in its place, above lines already shown, where it
// is easily missed (issue #331): "Late message from W1AW, higher up", with
// Show, which jumps to it, and a close button. Several wait their turn:
// each Show jumps to the next, oldest heard first. Hidden when none waits.
class LateStrip : public wxPanel
{
public:
    explicit LateStrip(wxWindow* parent);

    // A late line: its id in the chat, and who sent it.
    void add(uint64_t id, const std::string& from);
    void clear();
    size_t waiting() const { return late_.size(); }

    // Show pressed: jump to the line. False when it is no longer there,
    // and the next one is tried.
    void onShow(std::function<bool(uint64_t id)> fn) { onShow_ = std::move(fn); }
    // What Show does.
    void showNext();

private:
    void update();

    std::vector<std::pair<uint64_t, std::string>> late_;
    wxStaticText* label_ = nullptr;
    std::function<bool(uint64_t)> onShow_;
};

#endif
