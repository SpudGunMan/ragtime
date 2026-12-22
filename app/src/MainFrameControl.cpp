// The control socket's requests (ragtimectl, docs/CONTROL_SOCKET.md): the
// desk with a second way in. client::control answers them as JSON-RPC 2.0
// from the desk itself (MainFrame::deskAction and deskSnapshot, the ones a
// seated phone calls), so ragtimectl and Raggety can't come to disagree
// about what a roll call or a QSY means. ragtimectl turns its friendly
// words (MHz, on and off) into the requests.

#include "MainFrame.h"

#include <string>

#include "HostConnection.h"
#include "ragtime/client/Control.h"

using namespace ragtime;

std::string MainFrame::controlCommand(const std::string& line)
{
    client::Desk& desk = *this;
    return client::control::answer(desk, gearshift_.ladder(), line, HostConnection::nowMs());
}
