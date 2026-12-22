// The control socket's wire (client::control, docs/CONTROL_SOCKET.md):
// JSON-RPC 2.0 requests turned into desk actions and answers picked from
// the desk's snapshot, against a desk that records what it is asked.

#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Check.h"
#include "ragtime/client/Control.h"
#include "ragtime/json/Json.h"
#include "ragtime/plugin/Rpc.h"

using namespace ragtime;

namespace
{
struct FakeDesk : client::Desk
{
    std::vector<std::pair<std::string, std::string>> actions;
    std::string refuseWith;   // set: the next action is refused with this
    bool throwInvalid = false;
    bool badSnapshot = false;

    std::string deskSnapshot(uint64_t) override
    {
        if (badSnapshot) return "nothing";
        return "{\"ready\":true,\"ptt\":false,\"paused\":false,\"chat\":[{\"text\":\"long\"}],"
               "\"stations\":[{\"call\":\"W1AW\",\"snr\":\"+3 dB\"}],"
               "\"gear\":{\"auto\":true,\"mode\":\"cpm-4\",\"label\":\"Gear E2C\",\"ladder\":[{\"mode\":\"cpm-4\"}]},"
               "\"rig\":{\"dial\":7110000}}";
    }
    bool deskAction(const std::string& name, const std::string& value, uint64_t, std::string& error) override
    {
        if (throwInvalid) throw std::invalid_argument("Unknown action");
        actions.emplace_back(name, value);
        if (!refuseWith.empty())
        {
            error = refuseWith;
            return false;
        }
        return true;
    }
    std::vector<uint8_t> deskLiveBytes(const std::string&) override { return {}; }
    std::string deskUploadFolder() override { return {}; }
};

std::vector<gearbox::Gear> ladder()
{
    gearbox::Gear a;
    a.number = 1;
    a.mode = "cpm-4";
    a.name = "E2C";
    gearbox::Gear b;
    b.number = 2;
    b.mode = "ofdm-16";
    b.name = "K1k";
    return {a, b};
}

json::Value ask(FakeDesk& desk, const std::string& line)
{
    json::Value v;
    std::string error;
    const std::string out = client::control::answer(desk, ladder(), plugin::parseMessage(line), 1000);
    CHECK(!out.empty() && out.find('\n') == out.size() - 1);
    CHECK(json::parse(out, v, &error));
    return v;
}

int errorCode(const json::Value& v)
{
    const json::Value* e = v.objectAt("error");
    return e ? static_cast<int>(e->numberAt("code").value_or(0)) : 0;
}

std::string errorMessage(const json::Value& v)
{
    const json::Value* e = v.objectAt("error");
    const std::string* m = e ? e->stringAt("message") : nullptr;
    return m ? *m : std::string();
}
} // namespace

int main()
{
    // desk.status: the snapshot without its long lists, the gear without
    // its ladder, and the request's id back.
    {
        FakeDesk desk;
        json::Value v = ask(desk, R"({"jsonrpc":"2.0","id":7,"method":"desk.status"})");
        CHECK(v.stringAt("jsonrpc") && *v.stringAt("jsonrpc") == "2.0");
        CHECK_EQ(v.numberAt("id").value_or(0), 7.0);
        const json::Value* r = v.objectAt("result");
        CHECK(r != nullptr);
        if (r)
        {
            CHECK(r->boolAt("ready").value_or(false));
            CHECK(r->member("chat") == nullptr);
            CHECK(r->member("stations") == nullptr);
            CHECK(r->objectAt("rig") != nullptr);
            const json::Value* gear = r->objectAt("gear");
            CHECK(gear != nullptr && gear->member("ladder") == nullptr);
            CHECK(gear != nullptr && gear->stringAt("mode") && *gear->stringAt("mode") == "cpm-4");
        }
        CHECK(desk.actions.empty());
    }

    // desk.stations and desk.snapshot; a string id comes back as a string.
    {
        FakeDesk desk;
        json::Value v = ask(desk, R"({"jsonrpc":"2.0","id":"a","method":"desk.stations"})");
        CHECK(v.stringAt("id") && *v.stringAt("id") == "a");
        const json::Value* r = v.objectAt("result");
        CHECK(r && r->arrayAt("stations") && r->arrayAt("stations")->items.size() == 1);
        v = ask(desk, R"({"jsonrpc":"2.0","id":2,"method":"desk.snapshot"})");
        r = v.objectAt("result");
        CHECK(r && r->arrayAt("chat") != nullptr);
    }

    // The desk actions ragtimectl's words become.
    {
        FakeDesk desk;
        json::Value v = ask(desk, R"({"jsonrpc":"2.0","id":1,"method":"chat.send","params":{"text":"@N0CALL GE OM"}})");
        CHECK(v.boolAt("result").value_or(false));
        ask(desk, R"({"jsonrpc":"2.0","id":2,"method":"net.roll_call"})");
        ask(desk, R"({"jsonrpc":"2.0","id":3,"method":"desk.pause","params":{"on":true}})");
        ask(desk, R"({"jsonrpc":"2.0","id":4,"method":"desk.narrow","params":{"on":false}})");
        ask(desk, R"({"jsonrpc":"2.0","id":5,"method":"rig.auto_alc","params":{"on":true}})");
        ask(desk, R"({"jsonrpc":"2.0","id":6,"method":"rig.clear_trip"})");
        ask(desk, R"({"jsonrpc":"2.0","id":7,"method":"rig.tune"})");
        ask(desk, R"({"jsonrpc":"2.0","id":8,"method":"rig.qsy","params":{"hz":7110000}})");
        ask(desk, R"({"jsonrpc":"2.0","id":9,"method":"gear.auto"})");
        ask(desk, R"({"jsonrpc":"2.0","id":10,"method":"gear.set","params":{"gear":"k1k"}})");
        ask(desk, R"({"jsonrpc":"2.0","id":11,"method":"gear.set","params":{"gear":1}})");
        ask(desk, R"({"jsonrpc":"2.0","id":12,"method":"desk.action","params":{"name":"call","value":"W1AW"}})");
        ask(desk, R"({"jsonrpc":"2.0","id":13,"method":"desk.action","params":{"name":"pause","value":false}})");
        ask(desk, R"({"jsonrpc":"2.0","id":14,"method":"desk.action","params":{"name":"leave"}})");
        const std::vector<std::pair<std::string, std::string>> want = {
            {"broadcast", "@N0CALL GE OM"}, {"checkin", ""},       {"pause", "true"},    {"narrow", "false"},
            {"auto-alc", "true"},           {"clear-trip", ""},    {"atu-tune", ""},     {"qsy", "7110000"},
            {"gear-auto", "true"},          {"gear", "ofdm-16"},   {"gear", "cpm-4"},    {"call", "W1AW"},
            {"pause", "false"},             {"leave", ""},
        };
        CHECK_EQ(desk.actions.size(), want.size());
        for (size_t i = 0; i < want.size() && i < desk.actions.size(); i++)
        {
            CHECK_EQ(desk.actions[i].first, want[i].first);
            CHECK_EQ(desk.actions[i].second, want[i].second);
        }
    }

    // A refusal carries the desk's own reason, under Ragtime's own code.
    {
        FakeDesk desk;
        desk.refuseWith = "Sending is held: receive only";
        json::Value v = ask(desk, R"({"jsonrpc":"2.0","id":3,"method":"net.roll_call"})");
        CHECK_EQ(errorCode(v), client::control::REFUSED);
        CHECK_EQ(errorMessage(v), std::string("Sending is held: receive only"));
        CHECK_EQ(v.numberAt("id").value_or(0), 3.0);
        CHECK(v.member("result") == nullptr);

        FakeDesk thrower;
        thrower.throwInvalid = true;
        v = ask(thrower, R"({"jsonrpc":"2.0","id":4,"method":"desk.action","params":{"name":"nonsense"}})");
        CHECK_EQ(errorCode(v), client::control::REFUSED);
        CHECK_EQ(errorMessage(v), std::string("Unknown action"));

        // A gear off the ladder never reaches the desk.
        FakeDesk gears;
        v = ask(gears, R"({"jsonrpc":"2.0","id":5,"method":"gear.set","params":{"gear":"Z8k"}})");
        CHECK_EQ(errorCode(v), client::control::REFUSED);
        CHECK(gears.actions.empty());
    }

    // No snapshot to read from is Ragtime's own fault.
    {
        FakeDesk desk;
        desk.badSnapshot = true;
        for (const char* method : {"desk.status", "desk.stations", "desk.snapshot", "gear.list"})
        {
            const json::Value v = ask(desk, std::string(R"({"jsonrpc":"2.0","id":1,"method":")") + method + "\"}");
            CHECK_EQ(errorCode(v), -32603);
            CHECK_EQ(errorMessage(v), std::string("no snapshot"));
        }
    }

    // Bad params, unknown methods, and lines that aren't JSON-RPC.
    {
        FakeDesk desk;
        CHECK_EQ(errorCode(ask(desk, R"({"jsonrpc":"2.0","id":1,"method":"desk.pause","params":{"on":"yes"}})")), -32602);
        CHECK_EQ(errorCode(ask(desk, R"({"jsonrpc":"2.0","id":1,"method":"rig.qsy","params":{"hz":7.11}})")), -32602);
        CHECK_EQ(errorCode(ask(desk, R"({"jsonrpc":"2.0","id":1,"method":"chat.send","params":{"text":""}})")), -32602);
        CHECK_EQ(errorCode(ask(desk, R"({"jsonrpc":"2.0","id":1,"method":"chat.send","params":["hi"]})")), -32602);
        CHECK_EQ(errorCode(ask(desk, R"({"jsonrpc":"2.0","id":1,"method":"desk.action","params":{"value":"x"}})")), -32602);
        CHECK(desk.actions.empty());

        json::Value v = ask(desk, R"({"jsonrpc":"2.0","id":9,"method":"rollcall"})");
        CHECK_EQ(errorCode(v), -32601);
        CHECK_EQ(v.numberAt("id").value_or(0), 9.0);

        // The old plain words get a parse error that says where to look.
        v = ask(desk, "status");
        CHECK_EQ(errorCode(v), -32700);
        CHECK(errorMessage(v).find("JSON-RPC") != std::string::npos);
        CHECK(v.member("id") != nullptr && v.member("id")->isNull());

        CHECK_EQ(errorCode(ask(desk, R"({"id":1,"method":"desk.status"})")), -32600);
    }

    // A notification is done and answered with nothing.
    {
        FakeDesk desk;
        const plugin::Message m = plugin::parseMessage(R"({"jsonrpc":"2.0","method":"desk.pause","params":{"on":true}})");
        CHECK_EQ(client::control::answer(desk, ladder(), m, 1), std::string());
        CHECK_EQ(desk.actions.size(), size_t(1));
    }

    // methods lists every method once, each with what it does.
    {
        FakeDesk desk;
        json::Value v = ask(desk, R"({"jsonrpc":"2.0","id":1,"method":"methods"})");
        const json::Value* r = v.member("result");
        CHECK(r && r->isArray());
        std::set<std::string> names;
        for (const json::Value& m : r ? r->items : std::vector<json::Value>())
        {
            CHECK(m.stringAt("name") && names.insert(*m.stringAt("name")).second);
            CHECK(m.stringAt("params") && m.stringAt("does") && !m.stringAt("does")->empty());
        }
        CHECK(names.count("desk.status") == 1 && names.count("methods") == 1);
    }

    return ragtime_test::finish();
}
