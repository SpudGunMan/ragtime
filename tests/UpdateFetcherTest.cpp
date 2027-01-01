// UpdateFetcher over this system's own HTTP (libcurl, WinHTTP,
// NSURLSession), from a small web server on loopback: a page, a page that
// isn't there, a server that isn't there, and one that never answers.
// Needs no display and no internet.
#include "Check.h"
#include "UpdateFetcher.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include <wx/app.h>
#include <wx/socket.h>
#include <wx/thread.h>
#include <wx/timer.h>

#include "ragtime/Version.h"

namespace
{

constexpr unsigned short FIRST_PORT = 18431;
constexpr int SKIPPED = 77;

// Answers one request after another: /slow not at all, /missing 404.
class Server : public wxThread
{
public:
    explicit Server(std::unique_ptr<wxSocketServer> socket)
        : wxThread(wxTHREAD_JOINABLE)
        , socket_(std::move(socket))
    {
    }

    std::string heard()
    {
        wxCriticalSectionLocker lock(guard_);
        return heard_;
    }

protected:
    ExitCode Entry() override
    {
        while (!TestDestroy())
        {
            if (!socket_->WaitForAccept(0, 50)) continue;
            std::unique_ptr<wxSocketBase> peer(socket_->Accept(false));
            if (!peer) continue;
            peer->SetFlags(wxSOCKET_BLOCK);
            peer->SetTimeout(5);
            std::string request;
            char c = 0;
            while (request.find("\r\n\r\n") == std::string::npos && peer->Read(&c, 1).LastCount() == 1) request += c;
            {
                wxCriticalSectionLocker lock(guard_);
                heard_ = request;
            }
            if (request.find("GET /slow ") == 0)
            {
                held_ = std::move(peer);
                continue;
            }
            const bool missing = request.find("GET /missing ") == 0;
            const std::string body = missing ? "{}" : std::string(40000, 'x') + "\xc3\xa9";
            const std::string answer = std::string("HTTP/1.1 ") + (missing ? "404 Not Found" : "200 OK")
                                       + "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                                       + std::to_string(body.size()) + "\r\n\r\n" + body;
            peer->Write(answer.data(), (wxUint32)answer.size());
        }
        return nullptr;
    }

private:
    std::unique_ptr<wxSocketServer> socket_;
    std::unique_ptr<wxSocketBase> held_;
    wxCriticalSection guard_;
    std::string heard_;
};

class TestApp : public wxAppConsole
{
public:
    bool OnInit() override
    {
        wxSocketBase::Initialize();
        std::unique_ptr<wxSocketServer> socket;
        for (port_ = FIRST_PORT; port_ < FIRST_PORT + 20; port_++)
        {
            wxIPV4address at;
            at.Hostname("127.0.0.1");
            at.Service(port_);
            socket = std::make_unique<wxSocketServer>(at, wxSOCKET_BLOCK);
            if (socket->IsOk()) break;
            socket.reset();
        }
        if (!socket)
        {
            result_ = SKIPPED;
            return true;
        }
        server_ = std::make_unique<Server>(std::move(socket));
        server_->Run();
        fetcher_ = std::make_unique<UpdateFetcher>(
            [this](int status, const std::string& body, const std::string& error) { fetched(status, body, error); });
        fetcher_->start(url("/page"));
        CHECK(fetcher_->busy());
        late_.Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
            if (step_ == 4)
            {
                // Stopped half a second ago, and never heard from since; then
                // gone with a request on its way.
                step_++;
                fetcher_->start(url("/slow"));
                late_.StartOnce(500);
                return;
            }
            if (step_ == 5)
            {
                step_++;
                fetcher_.reset();
                late_.StartOnce(500);
                return;
            }
            CHECK(step_ == 6);      // or nothing came for 20 s
            ExitMainLoop();
        });
        late_.StartOnce(20000);
        return true;
    }

    int OnRun() override
    {
        if (result_ == SKIPPED) return SKIPPED;
        wxAppConsole::OnRun();
        return ragtime_test::finish();
    }

    int OnExit() override
    {
        late_.Stop();
        fetcher_.reset();
        if (server_) server_->Delete(nullptr, wxTHREAD_WAIT_BLOCK);
        server_.reset();
        wxSocketBase::Shutdown();
        return wxAppConsole::OnExit();
    }

private:
    std::string url(const std::string& path) const
    {
        return "http://127.0.0.1:" + std::to_string(port_) + path;
    }

    void fetched(int status, const std::string& body, const std::string& error)
    {
        CHECK(!fetcher_->busy());
        if (step_ == 0)
        {
#ifdef __APPLE__
            // App Transport Security may refuse plain HTTP; GitHub is HTTPS.
            if (status == 0)
            {
                std::printf("skipped: %s\n", error.c_str());
                result_ = SKIPPED;
                std::exit(SKIPPED);
            }
#endif
            CHECK_EQ(status, 200);
            CHECK_EQ(body.size(), (size_t)40002);
            CHECK(body.size() > 2 && body.substr(body.size() - 2) == "\xc3\xa9");
            CHECK_EQ(error, std::string());
            const std::string request = server_->heard();
            CHECK(request.find(std::string("User-Agent: Ragtime/") + ragtime::versionString() + "\r\n")
                  != std::string::npos);
            CHECK(request.find("application/vnd.github+json") != std::string::npos);
            fetcher_->start(url("/missing"));
        }
        else if (step_ == 1)
        {
            CHECK_EQ(status, 404);
            // Nobody there.
            fetcher_->start("http://127.0.0.1:1/");
        }
        else if (step_ == 2)
        {
            CHECK_EQ(status, 0);
            CHECK(!error.empty());
            fetcher_->start(url("/slow"));
            CallAfter([this]() {
                step_++;
                fetcher_->stop();
                CHECK(!fetcher_->busy());
                late_.StartOnce(500);
            });
        }
        else
            CHECK(false);
        step_++;
    }

    std::unique_ptr<UpdateFetcher> fetcher_;
    std::unique_ptr<Server> server_;
    wxTimer late_;
    unsigned short port_ = 0;
    int step_ = 0;
    int result_ = 0;
};

} // namespace

int main(int argc, char** argv)
{
    wxApp::SetInstance(new TestApp);
    return wxEntry(argc, argv);
}
