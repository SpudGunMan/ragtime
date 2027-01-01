#ifndef RAGTIME_UPDATE_WATCH_H
#define RAGTIME_UPDATE_WATCH_H

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <wx/weakref.h>
#include <wx/window.h>

#include "UpdateFetcher.h"
#include "ragtime/update/Checker.h"

// The update checker in the window (Jeff, 2027-01-01): asks GitHub as
// Ragtime starts and then once a day (update::Checker says what), and
// pops up an UpdateDialog when something is newer. Settings > Station
// turns it off; Help > Check for updates asks at once, on or off. A check
// by itself that fails says nothing: many stations have no internet.
class UpdateWatch
{
public:
    // note: a line for the flight recorder.
    UpdateWatch(wxWindow* parent, std::function<void(const std::string&)> note);

    void setOn(bool on);
    // The operator asks: the answer is shown whatever it is.
    void checkNow();
    // Once a second. host: data2g-host's answer to VERSION, or empty. free:
    // the operator isn't in the middle of something, so a popup may come.
    void tick(uint64_t nowMs, const std::string& host, bool free);

private:
    void fetched(int status, const std::string& body, const std::string& error);
    void showFound(uint64_t nowMs, bool free);
    void showAnswer(uint64_t nowMs);
    void show(const std::vector<ragtime::update::Offer>& offers, uint64_t nowMs);

    wxWindow* parent_;
    std::function<void(const std::string&)> note_;
    ragtime::update::Checker checker_;
    UpdateFetcher fetcher_;
    bool on_ = false;
    bool asked_ = false;        // Help > Check for updates, not yet answered
    uint64_t startMs_ = 0;      // the first check, a little after the window
    wxWeakRef<wxWindow> dialog_;    // while one is open
    std::string noted_;         // the last failure written down
};

#endif
