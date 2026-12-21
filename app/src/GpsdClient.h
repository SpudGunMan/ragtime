#ifndef RAGTIME_GPSD_CLIENT_H
#define RAGTIME_GPSD_CLIENT_H

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <wx/event.h>
#include <wx/socket.h>
#include <wx/timer.h>

#include "ragtime/globus/Globe.h"
#include "ragtime/radio/Gpsd.h"

// The socket to gpsd, for one position at a time: start() connects, asks
// (radio::GpsdAsk has the words), and hangs up once a fix or a reason why
// not has come. Not a standing connection: MainFrame asks again when it is
// due, and Settings when its button is pressed. Ragtime never starts
// gpsd; the operator runs it.
//
// The name is looked up on a thread of its own, so a slow DNS never holds
// the window, and each address it has is tried, IPv4 first; for
// 127.0.0.1, ::1 or localhost, both loopback addresses, since gpsd may
// listen on either alone.
class GpsdClient : public wxEvtHandler
{
public:
    // Called once for each start() that isn't stopped: a fix, or none and
    // why.
    using Done = std::function<void(const std::optional<ragtime::globus::LatLon>& fix, const std::string& why)>;

    explicit GpsdClient(Done done);
    ~GpsdClient() override;

    void start(const ragtime::radio::GpsdAddress& address);
    void stop();
    bool asking() const { return asking_; }

private:
    struct Lookup;

    void connect();
    void next(const std::string& why);
    void close();
    void finish(const std::optional<ragtime::globus::LatLon>& fix, const std::string& why);
    void onSocket(wxSocketEvent& event);
    void onTimer(wxTimerEvent& event);

    Done done_;
    wxTimer timer_;
    bool asking_ = false;
    ragtime::radio::GpsdAddress address_;
    std::shared_ptr<Lookup> lookup_;
    std::vector<std::shared_ptr<wxIPaddress>> addresses_;
    size_t at_ = 0;                 // the address being tried
    std::string failures_;          // "127.0.0.1 refused, ::1 refused"
    wxSocketClient* socket_ = nullptr;
    bool up_ = false;
    int ticks_ = 0;                 // since this step began
    ragtime::radio::GpsdAsk ask_;
};

#endif
