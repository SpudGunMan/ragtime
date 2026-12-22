// The control socket's wire (docs/CONTROL_SOCKET.md): JSON-RPC 2.0, framed
// as plugins frame it (docs/PLUGINS.md, plugin::Rpc), one request a line.
// Every method that does something is a desk action, the one a seated
// phone sends (client::Desk), and every answer that reads the station is
// picked out of the desk's snapshot, so ragtimectl and Raggety can't come
// to disagree about what a roll call or a QSY means. Socket-free: the app's
// ControlSocket moves the lines, and the GUI thread calls answer().
#ifndef RAGTIME_CLIENT_CONTROL_H
#define RAGTIME_CLIENT_CONTROL_H

#include <cstdint>
#include <string>
#include <vector>

#include "ragtime/client/Wire.h"
#include "ragtime/gearbox/Gearbox.h"

namespace ragtime::client::control
{
// The desk refused the action; the error's message is its reason, the same
// words a phone shows. JSON-RPC's own codes (plugin::ErrorCode) cover the
// rest.
constexpr int REFUSED = -32010;
// Something went wrong inside Ragtime answering.
constexpr int INTERNAL_ERROR = -32603;

// One method: its name and what it takes, for the "methods" answer.
struct Method
{
    const char* name;
    const char* params;   // "" when it takes none
    const char* does;
};
const std::vector<Method>& methods();

// The answer to one request line (without its newline), as one line without
// its newline; "" for a notification, which JSON-RPC answers with nothing.
// ladder is the gearshift's, for "gear.set" by short name or number.
std::string answer(Desk& desk, const std::vector<gearbox::Gear>& ladder, const std::string& line, uint64_t now);
} // namespace ragtime::client::control

#endif
