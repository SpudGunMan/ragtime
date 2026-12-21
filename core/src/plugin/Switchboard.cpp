#include "ragtime/plugin/Switchboard.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "ragtime/link/Data2GLink.h"
#include "ragtime/protocol/Hands.h"

namespace ragtime::plugin
{

std::string appName(uint16_t app)
{
    // PROTOCOL.md, "App numbers".
    switch (app)
    {
        case 1:
            return "Radio Arcade";
        case 2:
            return "Pixel QSO";
        case 3:
            return "Telautograph";
        case 4:
            return "Tic-tac-toe";
        default:
            return "app " + std::to_string(app);
    }
}

Switchboard::Switchboard(Air air) : air_(std::move(air))
{
}

void Switchboard::add(Link* link)
{
    if (link == nullptr || std::find(links_.begin(), links_.end(), link) != links_.end()) return;
    links_.push_back(link);
}

void Switchboard::remove(Link* link)
{
    links_.erase(std::remove(links_.begin(), links_.end(), link), links_.end());
    for (auto it = bursts_.begin(); it != bursts_.end();)
    {
        auto& outs = it->second;
        outs.erase(std::remove_if(outs.begin(), outs.end(), [link](const Out& o) { return o.link == link; }),
                   outs.end());
        it = outs.empty() ? bursts_.erase(it) : std::next(it);
    }
    for (auto it = session_.begin(); it != session_.end();)
        it = it->second.link == link ? session_.erase(it) : std::next(it);
    sealing_.erase(std::remove_if(sealing_.begin(), sealing_.end(), [link](const Sealing& s) { return s.out.link == link; }),
                   sealing_.end());
    // A window or Hand of its stays until the host is done with it.
    if (window_ && window_->link == link) window_->link = nullptr;
    if (hand_ && hand_->link == link) hand_->link = nullptr;
}

Notice Switchboard::noticeOf(Path path, const std::string& from, const protocol::App& app, uint64_t nowMs,
                             bool ours) const
{
    Notice n;
    n.path = path;
    n.from = from;
    n.to = app.to;
    n.text = app.notice;
    n.name = nameFor(app.app);
    n.ours = ours;
    n.app = app.app;
    n.time = (uint32_t)(nowMs / 1000);
    n.data = app.data;
    return n;
}

std::string Switchboard::nameFor(uint16_t app) const
{
    for (const Link* link : links_)
    {
        if (link->manifest().app == app && !link->manifest().name.empty()) return link->manifest().name;
    }
    return appName(app);
}

void Switchboard::pump(uint64_t nowMs)
{
    // Records held for a plugin starting: handed over once it has, or
    // dropped when the hold runs out.
    for (auto it = held_.begin(); it != held_.end();)
    {
        bool given = false;
        for (Link* link : links_)
        {
            if (link->manifest().app != it->heard.app.app || !link->started()) continue;
            link->heard(it->heard, nowMs);
            given = true;
        }
        if (given || nowMs >= it->untilMs)
            it = held_.erase(it);
        else
            ++it;
    }

    // Sealed messages whose seal has gone, or that waited too long for it.
    for (auto it = sealing_.begin(); it != sealing_.end();)
    {
        if (air_.sealed && air_.sealed(it->out.seq))
        {
            it->out.link->sealed(it->out.id);
            it = sealing_.erase(it);
        }
        else if (nowMs >= it->untilMs)
        {
            it = sealing_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    // A window the host never ended, and a Hand it never said went.
    if (window_ && window_->sentMs != 0
        && nowMs > window_->sentMs
                       + (uint64_t)((window_->delayS + link::HAND_SECONDS + 2.0 * link::HAND_SEARCH_S
                                     + link::HAND_DECODE_MAX_S + 5.0)
                                    * 1000.0))
        endWindow("done");
    if (hand_ && nowMs > hand_->untilMs) handGone("dropped");

    bool handsFree = !window_ && air_.listen && air_.windowFree && air_.windowFree(nowMs);
    std::vector<protocol::App> apps;
    std::vector<Out> outs;
    std::vector<std::string> names;
    collect(nowMs, false, apps, outs, names, handsFree);
    // A burst goes anyway: what waits to ride along goes in it.
    bool noHands = false;
    if (!apps.empty()) collect(nowMs, true, apps, outs, names, noHands);
    if (apps.empty()) return;

    std::string label;
    for (const std::string& n : names) label += (label.empty() ? "" : ", ") + n;
    std::vector<uint32_t> seqs;
    uint64_t burst = air_.broadcast ? air_.broadcast(apps, label, nowMs, seqs) : 0;
    if (burst == 0)
    {
        for (const Out& o : outs) o.link->failed(o.id, Reason::NotSent, nowMs);
        return;
    }
    for (size_t i = 0; i < outs.size() && i < seqs.size(); i++)
    {
        if (apps[i].sealed) outs[i].seq = seqs[i];
    }
    auto& carried = bursts_[burst];
    carried.insert(carried.end(), outs.begin(), outs.end());
}

void Switchboard::collect(uint64_t nowMs, bool riding, std::vector<protocol::App>& apps, std::vector<Out>& outs,
                          std::vector<std::string>& names, bool& handsFree)
{
    for (Link* link : links_)
    {
        for (Release& r : link->release(nowMs, riding, handsFree && !riding))
        {
            protocol::App app;
            app.app = link->manifest().app;
            app.to = r.send.to;
            app.notice = r.send.notice;
            app.start = r.send.start;
            app.sealed = r.send.sealed && r.send.path == Path::Broadcast;
            app.data = std::move(r.send.data);
            if (r.send.hands && r.send.path == Path::Broadcast)
            {
                handsFree = false;
                openWindow(link, r, std::move(app), nowMs);
                continue;
            }
            if (r.send.path == Path::Session)
            {
                uint64_t id = air_.session ? air_.session(app, nowMs) : 0;
                if (id == 0)
                {
                    link->failed(r.id, Reason::NoSession, nowMs);
                    continue;
                }
                session_[id] = {link, r.id, (uint32_t)(nowMs / 1000)};
                if (!app.notice.empty() && air_.notice) air_.notice(noticeOf(Path::Session, call_, app, nowMs, true));
                continue;
            }
            if (!app.notice.empty() && air_.notice) air_.notice(noticeOf(Path::Broadcast, call_, app, nowMs, true));
            outs.push_back({link, r.id, (uint32_t)(nowMs / 1000), 0, app.sealed});
            apps.push_back(std::move(app));
            std::string name = nameFor(link->manifest().app);
            if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
        }
    }
}

void Switchboard::openWindow(Link* link, Release& r, protocol::App app, uint64_t nowMs)
{
    const HandsAsk& ask = *r.send.hands;
    int channels = air_.handChannels ? air_.handChannels() : 0;
    if (ask.channels > 0) channels = std::min(channels, ask.channels);
    if (channels <= 0 || call_.empty())
    {
        link->failed(r.id, Reason::HandsUnavailable, nowMs);
        return;
    }
    // A round number of our own, never 0, never the last one.
    round_ = (uint16_t)(round_ * 40503u + (uint16_t)(nowMs ^ (nowMs >> 16)) + 1u);
    if (round_ == 0) round_ = 1;
    protocol::AppHands hands;
    hands.round = round_;
    hands.delayTenths = (uint8_t)std::lround(ask.delayS * 10.0);
    hands.channels = (uint8_t)channels;
    app.hands = hands;
    Air::Window w;
    w.delayS = hands.delayTenths / 10.0;
    w.tag = protocol::appHandTag(call_, app.app, round_);
    w.channels = channels;
    std::string name = nameFor(app.app);
    uint64_t burst = air_.listen(app, name + ", Hands", nowMs, w);
    if (burst == 0)
    {
        link->failed(r.id, Reason::NotSent, nowMs);
        return;
    }
    if (!app.notice.empty() && air_.notice) air_.notice(noticeOf(Path::Broadcast, call_, app, nowMs, true));
    bursts_[burst].push_back({link, r.id, (uint32_t)(nowMs / 1000), 0, false});
    OurWindow ow;
    ow.link = link;
    ow.id = r.id;
    ow.burst = burst;
    ow.app = app.app;
    ow.round = round_;
    ow.channels = channels;
    ow.delayS = w.delayS;
    window_ = ow;
}

void Switchboard::endWindow(const std::string& outcome)
{
    if (!window_) return;
    OurWindow w = std::move(*window_);
    window_.reset();
    if (w.link != nullptr) w.link->handsEnded(w.id, w.round, outcome, w.heard, w.shortMs);
}

void Switchboard::handGone(const std::string& state)
{
    if (!hand_) return;
    OurHand h = std::move(*hand_);
    hand_.reset();
    if (h.link != nullptr) h.link->handRaised(h.from, h.round, state, h.channel);
}

void Switchboard::handHeard(const link::HostLink::Event& e)
{
    OurWindow& w = *window_;
    std::optional<protocol::AppHand> hand = protocol::unpackAppHand(e.handPayload);
    // Not a plugin's Hand: a false decode, or someone else's.
    if (!hand) return;
    HandHeard out;
    out.id = w.id;
    out.round = w.round;
    out.call = hand->call;
    if (hand->hash)
    {
        out.hash = hand->hash;
        if (air_.findCall) out.call = air_.findCall(*hand->hash);
    }
    // A call in the wrong channel is a false decode.
    if (!out.call.empty() && !protocol::appHandChannelFits(out.call, w.app, w.round, e.number, w.channels)) return;
    if (!out.call.empty() && out.call == call_) return;
    if (!out.call.empty())
    {
        if (std::find(w.calls.begin(), w.calls.end(), out.call) != w.calls.end()) return;
        w.calls.push_back(out.call);
    }
    else
    {
        if (std::find(w.hashes.begin(), w.hashes.end(), *out.hash) != w.hashes.end()) return;
        w.hashes.push_back(*out.hash);
    }
    out.value = hand->value;
    out.snr = e.snr;
    out.channel = e.number;
    out.lateMs = (int)std::lround(e.value);
    w.heard++;
    if (w.link != nullptr) w.link->handHeard(out);
}

void Switchboard::onEvent(const link::HostLink::Event& e, uint64_t nowMs)
{
    (void)nowMs;
    using Type = link::HostLink::Event::Type;
    // The host has one window and one Hand at a time: while a plugin's is
    // with it, its events are the plugin's.
    switch (e.type)
    {
        case Type::HandArmed:
            if (window_ && e.id == window_->burst) window_->armed = true;
            break;
        case Type::Refused:
            if (e.text.rfind("HAND LISTEN", 0) == 0 && window_ && !window_->armed) endWindow("no_window");
            else if (e.text.rfind("HAND SEND", 0) == 0 && hand_) handGone("refused");
            break;
        case Type::HandHeard:
            if (window_ && window_->armed) handHeard(e);
            break;
        case Type::HandShort:
            if (window_ && window_->armed) window_->shortMs = (int)std::lround(e.value);
            break;
        case Type::HandEnd:
            if (window_ && window_->armed) endWindow("done");
            break;
        case Type::HandLost:
            if (window_ && e.id == window_->burst) endWindow("lost");
            break;
        case Type::HandSent:
            if (hand_) handGone("sent");
            break;
        case Type::HandDropped:
            if (hand_) handGone("dropped");
            break;
        default:
            break;
    }
}

std::string Switchboard::raise(Link* link, const std::string& from, uint16_t round, uint32_t value, uint64_t nowMs,
                               int& channel)
{
    if (link == nullptr) return "no_window";
    uint16_t app = link->manifest().app;
    TheirWindow* t = nullptr;
    for (auto it = theirs_.rbegin(); it != theirs_.rend(); ++it)
    {
        if (it->from == from && it->round == round && it->app == app)
        {
            t = &*it;
            break;
        }
    }
    if (t == nullptr) return "no_window";
    if (t->raised) return "raised";
    double within = std::max(0.0, t->delayS - RAISE_MARGIN_S);
    if (nowMs > t->heardMs + (uint64_t)(within * 1000.0)) return "too_late";
    if (t->ref < 0) return "no_reference";
    if (hand_) return "busy";
    if (call_.empty()) return "no_callsign";
    const std::function<int()>& ours = t->wide ? air_.wideHandChannels : air_.handChannels;
    int width = std::min(t->channels, ours ? ours() : 0);
    if (width <= 0 || !air_.raise) return "hands_unavailable";
    protocol::AppHand hand;
    hand.call = call_;
    hand.value = value;
    uint64_t payload = protocol::packAppHand(hand);
    if (payload == 0) return "no_callsign";
    int c = protocol::appHandChannel(call_, app, round, width);
    std::string why = air_.raise(t->ref, protocol::appHandTag(from, app, round), t->delayS, c, payload, nowMs, t->wide);
    if (!why.empty()) return why;
    t->raised = true;
    channel = c;
    OurHand h;
    h.link = link;
    h.from = from;
    h.round = round;
    h.channel = c;
    h.untilMs = nowMs + (uint64_t)((t->delayS + 30.0) * 1000.0);
    hand_ = h;
    return std::string();
}

std::vector<protocol::App> Switchboard::takeRiders(uint64_t nowMs)
{
    std::vector<protocol::App> apps;
    std::vector<std::string> names;
    riders_.clear();
    bool noHands = false;
    collect(nowMs, true, apps, riders_, names, noHands);
    return apps;
}

void Switchboard::ridersWent(uint64_t burst, const std::vector<uint32_t>& seqs, uint64_t nowMs)
{
    std::vector<Out> outs = std::move(riders_);
    riders_.clear();
    if (burst == 0)
    {
        for (const Out& o : outs) o.link->failed(o.id, Reason::NotSent, nowMs);
        return;
    }
    for (size_t i = 0; i < outs.size() && i < seqs.size(); i++)
        if (outs[i].sealed) outs[i].seq = seqs[i];
    auto& carried = bursts_[burst];
    carried.insert(carried.end(), outs.begin(), outs.end());
}

void Switchboard::burstSettled(uint64_t burst, bool sent, uint32_t timeS, uint64_t nowMs)
{
    if (window_ && window_->burst == burst)
    {
        if (sent) window_->sentMs = nowMs == 0 ? 1 : nowMs;
        else endWindow("not_sent");
    }
    auto it = bursts_.find(burst);
    if (it == bursts_.end()) return;
    std::vector<Out> outs = std::move(it->second);
    bursts_.erase(it);
    for (const Out& o : outs)
    {
        if (sent)
        {
            o.link->transmitted(o.id, timeS, o.madeS);
            if (o.seq != 0) sealing_.push_back({o, nowMs + SEAL_WATCH_MS});
        }
        else
            o.link->failed(o.id, Reason::NotSent, nowMs);
    }
}

void Switchboard::sessionTransmitted(uint64_t id, uint32_t timeS)
{
    auto it = session_.find(id);
    if (it != session_.end()) it->second.link->transmitted(it->second.id, timeS, it->second.madeS);
}

void Switchboard::sessionDelivered(uint64_t id)
{
    auto it = session_.find(id);
    if (it == session_.end()) return;
    it->second.link->delivered(it->second.id);
    session_.erase(it);
}

void Switchboard::sessionEnded()
{
    session_.clear();
}

bool Switchboard::noticeSeen(const protocol::Record& record, Path path)
{
    // An App record isn't an item: its seq is the newest item's, so the
    // whole record tells one from the next.
    std::vector<uint8_t> coded = protocol::encodeRecord(record);
    uint64_t hash = 1469598103934665603ull;
    for (uint8_t c : coded) hash = (hash ^ c) * 1099511628211ull;
    NoticeKey key{(int)path, record.header.callsign, record.header.time, hash};
    if (std::find(notices_.begin(), notices_.end(), key) != notices_.end()) return true;
    notices_.push_back(key);
    while (notices_.size() > NOTICES_REMEMBERED) notices_.pop_front();
    return false;
}

void Switchboard::heard(Path path, const protocol::Record& record, uint32_t heardS, std::optional<double> snr,
                        const std::string& locator, uint64_t nowMs, bool repaired, std::optional<link::HandRef> ref)
{
    const protocol::App* app = record.as<protocol::App>();
    if (app == nullptr || app->app == protocol::APP_NONE || app->app == protocol::APP_RESERVED) return;
    if (!call_.empty() && record.header.callsign == call_) return;

    if (!app->notice.empty() && air_.notice && !noticeSeen(record, path))
    {
        Notice n = noticeOf(path, record.header.callsign, *app, 0, false);
        n.time = record.header.time;
        air_.notice(n);
    }

    Heard h;
    h.path = path;
    h.header = record.header;
    h.app = *app;
    h.heardS = heardS;
    h.snr = snr;
    h.locator = locator;
    h.repaired = repaired;
    // A window after its burst: remembered, so its plugin can answer it.
    if (app->hands && path == Path::Broadcast && !repaired)
    {
        TheirWindow t;
        t.from = record.header.callsign;
        t.app = app->app;
        t.round = app->hands->round;
        t.ref = ref ? ref->id : -1;
        t.delayS = app->hands->delayTenths / 10.0;
        // A window whose channels we can't read is one we can't answer.
        if (std::optional<protocol::HandWindowChannels> window = protocol::handWindowOf(app->hands->channels))
        {
            t.channels = window->count;
            t.wide = window->wide;
        }
        t.heardMs = nowMs;
        bool again = std::any_of(theirs_.begin(), theirs_.end(), [&](const TheirWindow& o) {
            return o.from == t.from && o.app == t.app && o.round == t.round;
        });
        if (!again) theirs_.push_back(t);
        while (theirs_.size() > WINDOWS_REMEMBERED) theirs_.pop_front();
        HeardHands hh;
        hh.round = t.round;
        hh.delayS = t.delayS;
        hh.channels = t.channels;
        hh.raiseWithinS = std::max(0.0, t.delayS - RAISE_MARGIN_S);
        if (!ref) hh.cannot = "no_reference";
        else if (t.channels <= 0) hh.cannot = "hands_unavailable";
        h.hands = hh;
    }

    bool started = false;
    for (Link* link : links_)
    {
        if (link->manifest().app != app->app) continue;
        if (link->started())
        {
            link->heard(h, nowMs);
            started = true;
        }
    }
    if (started) return;
    // A plugin to start for it, or one starting already: held a while.
    bool forUs = app->to.empty() || app->to == call_;
    bool starting = false;
    for (const Link* link : links_)
    {
        if (link->manifest().app == app->app) starting = true;
    }
    if (!starting && app->start && forUs && air_.startWanted) starting = air_.startWanted(app->app);
    if (!starting) return;
    held_.push_back({h, nowMs + START_HOLD_MS});
    while (held_.size() > MAX_START_HELD) held_.pop_front();
}

size_t Switchboard::onTheirWay() const
{
    size_t n = session_.size();
    for (const auto& b : bursts_) n += b.second.size();
    return n;
}

} // namespace ragtime::plugin
