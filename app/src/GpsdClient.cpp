#include "GpsdClient.h"

#include <mutex>
#include <thread>
#include <utility>

#include "Language.h"

namespace
{

constexpr int TICK_MS = 100;
constexpr int LOOKUP_TICKS = 10 * 1000 / TICK_MS;
constexpr int CONNECT_TICKS = 3 * 1000 / TICK_MS;
// gpsd wakes a sleeping receiver when someone asks, and a serial one says
// where it is once a second.
constexpr int FIX_TICKS = 15 * 1000 / TICK_MS;

bool loopback(const std::string& host)
{
    return host == "localhost" || host == "127.0.0.1" || host == "::1";
}

} // namespace

// The thread keeps its own share, so quitting never waits for a slow DNS.
struct GpsdClient::Lookup
{
    std::mutex mutex;
    bool done = false;
    std::vector<std::shared_ptr<wxIPaddress>> addresses;
};

GpsdClient::GpsdClient(Done done)
    : done_(std::move(done))
    , timer_(this)
{
    Bind(wxEVT_SOCKET, &GpsdClient::onSocket, this);
    Bind(wxEVT_TIMER, &GpsdClient::onTimer, this);
}

GpsdClient::~GpsdClient()
{
    stop();
}

void GpsdClient::start(const ragtime::radio::GpsdAddress& address)
{
    stop();
    asking_ = true;
    address_ = address;
    ask_ = ragtime::radio::GpsdAsk();
    failures_.clear();
    ticks_ = 0;
    lookup_ = std::make_shared<Lookup>();
    std::shared_ptr<Lookup> mine = lookup_;
    std::thread([mine, address]() {
        const bool here = loopback(address.host);
        std::vector<std::shared_ptr<wxIPaddress>> found;
        auto v4 = std::make_shared<wxIPV4address>();
        if (v4->Hostname(wxString::FromUTF8(here ? std::string("127.0.0.1") : address.host))) found.push_back(v4);
#if wxUSE_IPV6
        auto v6 = std::make_shared<wxIPV6address>();
        if (v6->Hostname(wxString::FromUTF8(here ? std::string("::1") : address.host))) found.push_back(v6);
#endif
        for (const std::shared_ptr<wxIPaddress>& a : found) a->Service((unsigned short)address.port);
        std::lock_guard<std::mutex> lock(mine->mutex);
        mine->addresses = std::move(found);
        mine->done = true;
    }).detach();
    timer_.Start(TICK_MS);
}

void GpsdClient::stop()
{
    asking_ = false;
    timer_.Stop();
    lookup_.reset();
    close();
}

void GpsdClient::close()
{
    up_ = false;
    if (socket_ == nullptr) return;
    socket_->Notify(false);
    socket_->Destroy();
    socket_ = nullptr;
}

void GpsdClient::finish(const std::optional<ragtime::globus::LatLon>& fix, const std::string& why)
{
    stop();
    // A copy: what it calls may start the next ask.
    Done done = done_;
    if (done) done(fix, why);
}

void GpsdClient::connect()
{
    ticks_ = 0;
    socket_ = new wxSocketClient(wxSOCKET_NOWAIT);
    socket_->SetEventHandler(*this);
    socket_->SetNotify(wxSOCKET_CONNECTION_FLAG | wxSOCKET_INPUT_FLAG | wxSOCKET_LOST_FLAG);
    socket_->Notify(true);
    socket_->Connect(*addresses_[at_], false);
}

void GpsdClient::next(const std::string& why)
{
    close();
    failures_ += (failures_.empty() ? "" : ", ") + std::string(addresses_[at_]->IPAddress().utf8_str()) + " " + why;
    if (++at_ < addresses_.size())
        connect();
    else
        finish(std::nullopt, subst(tr("no gpsd at {0}: {1}"), {address_.name(), failures_}));
}

void GpsdClient::onSocket(wxSocketEvent& event)
{
    if (socket_ == nullptr || event.GetSocket() != socket_) return;
    switch (event.GetSocketEvent())
    {
        case wxSOCKET_CONNECTION:
        {
            up_ = true;
            ticks_ = 0;
            // One short line on a fresh connection: it goes whole.
            const std::string request = ragtime::radio::GpsdAsk::request();
            socket_->Write(request.data(), (wxUint32)request.size());
            break;
        }
        case wxSOCKET_INPUT:
        {
            char buffer[4096];
            while (!ask_.fix())
            {
                socket_->Read(buffer, sizeof buffer);
                size_t n = socket_->LastReadCount();
                if (n == 0) break;
                ask_.bytes(buffer, n);
            }
            if (ask_.fix()) finish(ask_.fix(), std::string());
            break;
        }
        case wxSOCKET_LOST:
            if (up_)
                finish(std::nullopt, subst(tr("gpsd at {0} closed the connection"), {address_.name()}));
            else
                next(tr("refused"));
            break;
        case wxSOCKET_OUTPUT:
            break;
    }
}

void GpsdClient::onTimer(wxTimerEvent&)
{
    if (!asking_) return;
    ++ticks_;
    if (lookup_)
    {
        {
            std::lock_guard<std::mutex> lock(lookup_->mutex);
            if (!lookup_->done && ticks_ <= LOOKUP_TICKS) return;
            addresses_ = lookup_->done ? lookup_->addresses : std::vector<std::shared_ptr<wxIPaddress>>();
        }
        lookup_.reset();
        at_ = 0;
        if (addresses_.empty())
            finish(std::nullopt, subst(tr("can't find {0}"), {address_.host}));
        else
            connect();
        return;
    }
    if (!up_ && ticks_ > CONNECT_TICKS)
        next(tr("didn't answer"));
    else if (up_ && ticks_ > FIX_TICKS)
        finish(std::nullopt, ask_.problem());
}
