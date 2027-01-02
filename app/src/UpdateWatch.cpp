#include "UpdateWatch.h"

#include <cstdlib>
#include <utility>

#include <wx/msgdlg.h>

#include "BuildInfo.h"
#include "Language.h"
#include "Prefs.h"
#include "UpdateDialog.h"

using ragtime::update::Offer;

namespace
{

// Time for the window to settle and data2g-host to say its version, so
// what is newer comes in one popup.
constexpr uint64_t START_MS = 15 * 1000;
// Later: a little under a day, so a station started at the same hour every
// day is told again the next.
constexpr uint64_t AGAIN_MS = 20ull * 60 * 60 * 1000;

const char* skipKey(const Offer& offer)
{
    return offer.kind == Offer::Kind::Data2G ? keys::UPDATES_SKIP_DATA2G : keys::UPDATES_SKIP;
}

const char* againKey(const Offer& offer)
{
    return offer.kind == Offer::Kind::Data2G ? keys::UPDATES_AGAIN_DATA2G : keys::UPDATES_AGAIN;
}

bool wanted(const Offer& offer, uint64_t nowMs)
{
    if (loadString(skipKey(offer), "") == offer.id) return false;
    const uint64_t again = std::strtoull(loadString(againKey(offer), "0").c_str(), nullptr, 10);
    // Further off than it is ever set: the clock was put back since.
    return nowMs >= again || again > nowMs + AGAIN_MS;
}

} // namespace

UpdateWatch::UpdateWatch(wxWindow* parent, std::function<void(const std::string&)> note)
    : parent_(parent)
    , note_(std::move(note))
    , checker_(thisBuild())
    , fetcher_([this](int status, const std::string& body, const std::string& error) { fetched(status, body, error); })
{
}

void UpdateWatch::setOn(bool on)
{
    if (on == on_) return;
    on_ = on;
    if (on) checker_.checkNow();
}

void UpdateWatch::checkNow()
{
    asked_ = true;
    checker_.checkNow();
}

void UpdateWatch::tick(uint64_t nowMs, const std::string& host, bool free)
{
    checker_.setData2G(host);
    if (startMs_ == 0) startMs_ = nowMs + START_MS;
    // startMs_ far off: the clock was put back.
    if (!asked_ && (!on_ || (nowMs < startMs_ && startMs_ <= nowMs + START_MS))) return;
    if (fetcher_.busy()) return;
    if (std::optional<std::string> path = checker_.next(nowMs))
    {
        fetcher_.start(loadString(keys::UPDATES_API, "https://api.github.com") + *path);
        return;
    }
    if (!checker_.idle(nowMs)) return;
    if (asked_)
        showAnswer(nowMs);
    else
        showFound(nowMs, free);
}

void UpdateWatch::fetched(int status, const std::string& body, const std::string& error)
{
    const uint64_t now = (uint64_t)wxGetUTCTimeMillis().GetValue();
    if (status == 200)
    {
        checker_.answered(body, now);
        noted_.clear();
        return;
    }
    checker_.failed(status, now);
    // A commit GitHub doesn't know (404) is an answer.
    std::string why = "Update check: " + (status == 0 ? error : "GitHub answered " + std::to_string(status));
    if (status != 404 && why != noted_) note_(why);
    noted_ = why;
}

void UpdateWatch::showFound(uint64_t nowMs, bool free)
{
    if (!free || dialog_) return;
    std::vector<Offer> offers;
    if (checker_.ragtime() && wanted(*checker_.ragtime(), nowMs)) offers.push_back(*checker_.ragtime());
    if (std::optional<Offer> data2g = checker_.data2g(); data2g && wanted(*data2g, nowMs)) offers.push_back(*data2g);
    if (!offers.empty()) show(offers, nowMs);
}

void UpdateWatch::show(const std::vector<Offer>& offers, uint64_t nowMs)
{
    // One left open from before says the same or less.
    if (dialog_) dialog_->Close();
    for (const Offer& offer : offers)
    {
        note_("Update found: " + offer.theirs + (offer.kind == Offer::Kind::Data2G ? " of Data2G" : " of Ragtime")
              + ", here " + offer.yours);
        // Not again until tomorrow, whatever is pressed.
        saveString(againKey(offer), std::to_string(nowMs + AGAIN_MS));
    }
    auto* dialog = new UpdateDialog(parent_, offers, [](const Offer& offer) { saveString(skipKey(offer), offer.id); });
    dialog_ = dialog;
    dialog->ShowWithoutActivating();
}

void UpdateWatch::showAnswer(uint64_t nowMs)
{
    asked_ = false;
    std::vector<Offer> offers;
    if (checker_.ragtime()) offers.push_back(*checker_.ragtime());
    if (std::optional<Offer> data2g = checker_.data2g()) offers.push_back(*data2g);
    if (!offers.empty())
    {
        show(offers, nowMs);
        return;
    }
    const ragtime::update::Build& build = checker_.build();
    std::string text;
    if (!checker_.ragtimeKnown())
        text = tr("GitHub couldn't be reached, or wouldn't answer, so there is no telling whether Ragtime is up to date. "
                  "Is this computer on the internet?");
    else if (build.release || checker_.releasesOnly())
        text = subst(tr("No release of Ragtime is newer than this one, {0}."), {build.version});
    else
        text = tr("This copy of Ragtime has everything that is on main.");
    if (!checker_.data2gHost().empty() && checker_.data2gKnown())
        text += "\n\n" + subst(tr("No release of Data2G is newer than yours, {0}."), {checker_.data2gHost()});
    else if (checker_.data2gHost().empty())
        text += "\n\n" + std::string(tr("Data2G wasn't checked: none is connected."));
    // Not from inside the window's clock, which would stand still until OK.
    parent_->CallAfter([parent = parent_, text]() {
        wxMessageBox(wxString::FromUTF8(text), _("Updates"), wxOK | wxICON_INFORMATION, parent);
    });
}
