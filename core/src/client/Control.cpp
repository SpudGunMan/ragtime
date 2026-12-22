#include "ragtime/client/Control.h"

#include <cctype>
#include <cmath>
#include <exception>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <stdexcept>

#include "ragtime/plugin/Rpc.h"

namespace ragtime::client::control
{
namespace
{
// What a method gives back: a result, or an error with its code.
struct Outcome
{
    json::Value result;
    int code = 0;          // 0: result holds the answer
    std::string message;
};

Outcome done(json::Value v) { return Outcome{std::move(v), 0, {}}; }
Outcome error(int code, const std::string& message) { return Outcome{json::Value(), code, message}; }
Outcome badParams(const std::string& why) { return error(plugin::INVALID_PARAMS, why); }

std::string lower(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The members of `from` named in `keys` that it has.
json::Value pick(const json::Value& from, std::initializer_list<const char*> keys)
{
    json::Value v = json::Value::object();
    for (const char* key : keys)
        if (const json::Value* m = from.member(key)) v.set(key, *m);
    return v;
}

// The value a desk action takes: its strings, "true" and "false" for a
// boolean, a whole number without a point.
std::optional<std::string> deskValue(const json::Value& v)
{
    if (v.isNull()) return std::string();
    if (v.isString()) return v.string;
    if (v.isBool()) return std::string(v.boolean ? "true" : "false");
    if (v.isNumber() && std::isfinite(v.number))
    {
        if (v.number == std::floor(v.number) && std::fabs(v.number) < 9.007199254740992e15)
            return std::to_string(static_cast<long long>(v.number));
        return json::write(v);
    }
    return std::nullopt;
}

struct Call
{
    Desk& desk;
    const std::vector<gearbox::Gear>& ladder;
    const json::Value& params;   // an object (empty when none came)
    uint64_t now;

    Outcome action(const std::string& name, const std::string& value) const
    {
        std::string why;
        try
        {
            if (desk.deskAction(name, value, now, why)) return done(json::Value::of(true));
        }
        catch (const std::invalid_argument& e)
        {
            why = e.what();
        }
        return error(REFUSED, why.empty() ? "Ragtime refused " + name : why);
    }

    std::optional<json::Value> snapshot() const
    {
        json::Value snap;
        if (!json::parse(desk.deskSnapshot(now), snap, nullptr) || !snap.isObject()) return std::nullopt;
        return snap;
    }

    // A boolean member "on": the switches take only true or false.
    Outcome onOff(const std::string& name) const
    {
        const std::optional<bool> on = params.boolAt("on");
        if (!on) return badParams("{\"on\": true|false}");
        return action(name, *on ? "true" : "false");
    }
};

Outcome status(const Call& c)
{
    const std::optional<json::Value> snap = c.snapshot();
    if (!snap) return error(INTERNAL_ERROR, "no snapshot");
    // Everything but the long lists (the chat, files and stations), and the
    // gear without its ladder: gear.list gives that.
    json::Value v = pick(*snap, {"ready", "ptt", "busy", "paused", "narrow", "mode", "channel", "active", "peer",
                                 "sessionStatus", "rig"});
    if (const json::Value* gear = snap->objectAt("gear"))
        v.set("gear", pick(*gear, {"auto", "waiting", "mode", "label", "speed", "bps", "snr", "snrFrom", "pathLabel"}));
    return done(std::move(v));
}

Outcome stations(const Call& c)
{
    const std::optional<json::Value> snap = c.snapshot();
    if (!snap) return error(INTERNAL_ERROR, "no snapshot");
    return done(pick(*snap, {"stations"}));
}

Outcome snapshot(const Call& c)
{
    const std::optional<json::Value> snap = c.snapshot();
    if (!snap) return error(INTERNAL_ERROR, "no snapshot");
    return done(*snap);
}

Outcome deskAction(const Call& c)
{
    const std::string* name = c.params.stringAt("name");
    if (name == nullptr || name->empty()) return badParams("{\"name\": ACTION, \"value\": VALUE}");
    const json::Value* raw = c.params.member("value");
    const std::optional<std::string> value = deskValue(raw ? *raw : json::Value());
    if (!value) return badParams("value must be a string, number or boolean");
    return c.action(*name, *value);
}

Outcome chatSend(const Call& c)
{
    const std::string* text = c.params.stringAt("text");
    if (text == nullptr) return badParams("{\"text\": LINE}");
    if (text->empty()) return badParams("nothing to send");
    return c.action("broadcast", *text);
}

Outcome qsy(const Call& c)
{
    // Hz on the wire, as the desk takes it; ragtimectl turns MHz into Hz.
    const std::optional<double> hz = c.params.numberAt("hz");
    if (!hz || !(*hz >= 100e3 && *hz <= 500e6)) return badParams("{\"hz\": 7110000}");
    return c.action("qsy", std::to_string(static_cast<uint64_t>(std::llround(*hz))));
}

Outcome gearList(const Call& c)
{
    const std::optional<json::Value> snap = c.snapshot();
    if (!snap) return error(INTERNAL_ERROR, "no snapshot");
    const json::Value* gear = snap->objectAt("gear");
    return done(gear ? *gear : json::Value::object());
}

Outcome gearSet(const Call& c)
{
    // A short name (G2C), a Data2G mode or a ladder number: the desk takes
    // the Data2G mode.
    const json::Value* raw = c.params.member("gear");
    const std::optional<std::string> want = raw ? deskValue(*raw) : std::nullopt;
    if (!want || want->empty()) return badParams("{\"gear\": NAME|MODE|NUMBER}");
    const std::string w = lower(*want);
    for (const gearbox::Gear& g : c.ladder)
        if (lower(g.name) == w || lower(g.mode) == w || std::to_string(g.number) == w) return c.action("gear", g.mode);
    return error(REFUSED, "no gear " + *want + " (try gear.list)");
}

Outcome listMethods(const Call&)
{
    json::Value list = json::Value::array();
    for (const Method& m : methods())
    {
        json::Value one = json::Value::object();
        one.set("name", json::Value::of(m.name));
        one.set("params", json::Value::of(m.params));
        one.set("does", json::Value::of(m.does));
        list.push(std::move(one));
    }
    return done(std::move(list));
}

using Handler = std::function<Outcome(const Call&)>;

const std::map<std::string, Handler>& handlers()
{
    static const std::map<std::string, Handler> table = {
        {"desk.status", status},
        {"desk.stations", stations},
        {"desk.snapshot", snapshot},
        {"desk.action", deskAction},
        {"chat.send", chatSend},
        {"net.roll_call", [](const Call& c) { return c.action("checkin", ""); }},
        {"desk.pause", [](const Call& c) { return c.onOff("pause"); }},
        {"desk.narrow", [](const Call& c) { return c.onOff("narrow"); }},
        {"rig.auto_alc", [](const Call& c) { return c.onOff("auto-alc"); }},
        {"rig.clear_trip", [](const Call& c) { return c.action("clear-trip", ""); }},
        {"rig.tune", [](const Call& c) { return c.action("atu-tune", ""); }},
        {"rig.qsy", qsy},
        {"gear.list", gearList},
        {"gear.auto", [](const Call& c) { return c.action("gear-auto", "true"); }},
        {"gear.set", gearSet},
        {"methods", listMethods},
    };
    return table;
}
} // namespace

const std::vector<Method>& methods()
{
    static const std::vector<Method> list = {
        {"desk.status", "", "The host link, Pause and 500 Hz, the ragchew, the gear and the rig"},
        {"desk.stations", "", "Stations heard, newest first"},
        {"desk.snapshot", "", "The whole snapshot a seated phone gets"},
        {"desk.action", "{name, value}", "Any desk action by its own name, as a phone sends it"},
        {"chat.send", "{text}", "A chat line, exactly as if typed in the entry line"},
        {"net.roll_call", "", "Request roll call, or a check-in when a roll call can't go"},
        {"desk.pause", "{on}", "Pause sending"},
        {"desk.narrow", "{on}", "500 Hz modes only"},
        {"rig.auto_alc", "{on}", "The Auto ALC box"},
        {"rig.clear_trip", "", "Clear an SWR trip"},
        {"rig.tune", "", "Start the rig's antenna tuner"},
        {"rig.qsy", "{hz}", "Change the rig's frequency, as a pick on the dial does"},
        {"gear.list", "", "The gearshift, with its ladder"},
        {"gear.auto", "", "The gearshift back to Auto"},
        {"gear.set", "{gear}", "Pick a gear by short name, Data2G mode or ladder number"},
        {"methods", "", "This list"},
    };
    return list;
}

std::string answer(Desk& desk, const std::vector<gearbox::Gear>& ladder, const std::string& line, uint64_t now)
{
    const plugin::Message m = plugin::parseMessage(line);
    std::string out;
    if (m.kind == plugin::Message::Kind::Invalid)
    {
        std::string why = m.errorMessage;
        if (m.errorCode == plugin::PARSE_ERROR)
            why += " (the socket speaks JSON-RPC 2.0: docs/CONTROL_SOCKET.md, or use ragtimectl)";
        out = plugin::errorLine(json::Value(), m.errorCode, why);
    }
    else if (m.kind != plugin::Message::Kind::Request && m.kind != plugin::Message::Kind::Notification)
        out = plugin::errorLine(json::Value(), plugin::INVALID_REQUEST, "a request has a method");
    else
    {
        const bool answerIt = m.kind == plugin::Message::Kind::Request;
        Outcome o;
        auto it = handlers().find(m.method);
        if (it == handlers().end())
            o = error(plugin::METHOD_NOT_FOUND, "no method " + m.method + " (try methods)");
        else if (!m.params.isNull() && !m.params.isObject())
            o = badParams("params must be an object");
        else
        {
            const json::Value params = m.params.isObject() ? m.params : json::Value::object();
            try
            {
                o = it->second(Call{desk, ladder, params, now});
            }
            catch (const std::exception& e)
            {
                o = error(INTERNAL_ERROR, e.what());
            }
        }
        if (!answerIt) return std::string();
        out = o.code == 0 ? plugin::resultLine(m.id, o.result) : plugin::errorLine(m.id, o.code, o.message);
    }
    if (!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}
} // namespace ragtime::client::control
