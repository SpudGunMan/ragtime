#include "UpdateFetcher.h"

#include <utility>

#include <wx/utils.h>

// On Linux the system's libcurl, loaded at run time as the spell checker
// is, on a thread of its own. Not wxWebRequest, which is libcurl there too:
// in wxGTK 3.2 a connection refused brings its event loop several events
// at once for a socket it drops at the first, and Ragtime crashed with it
// (2027-01-01). WinHTTP and NSURLSession don't go through that loop.
#if defined(__linux__) || (defined(__UNIX__) && !defined(__APPLE__))
#define RAGTIME_FETCH_CURL 1
#include <dlfcn.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>

#include <wx/filefn.h>
#else
#include <wx/stream.h>
#include <wx/webrequest.h>
#endif

#include "ragtime/Version.h"

namespace
{

// A check is worth half a minute; the next comes in an hour.
constexpr int TIMEOUT_MS = 30 * 1000;
// GitHub's answers are some tens of KB.
constexpr size_t MOST_BYTES = 4 * 1024 * 1024;
// Asked for by name, and what GitHub gives anyway: wxWebRequest on Windows
// sends an "Accept: */*" of its own too.
constexpr const char* JSON_TYPE = "application/vnd.github+json";

} // namespace

#if defined(RAGTIME_FETCH_CURL)

namespace
{

// The few calls used of libcurl, whose numbers never change (curl/curl.h);
// so the build needs none of its headers.
struct Curl
{
    int (*globalInit)(long) = nullptr;
    void* (*init)() = nullptr;
    int (*setopt)(void*, int, ...) = nullptr;
    int (*perform)(void*) = nullptr;
    int (*getinfo)(void*, int, ...) = nullptr;
    const char* (*error)(int) = nullptr;
    void (*cleanup)(void*) = nullptr;
    void* (*append)(void*, const char*) = nullptr;
    void (*freeList)(void*) = nullptr;
};

constexpr int WRITEDATA = 10001;
constexpr int URL = 10002;
constexpr int TIMEOUT = 13;
constexpr int HTTPHEADER = 10023;
constexpr int NOPROGRESS = 43;
constexpr int FOLLOWLOCATION = 52;
constexpr int XFERINFODATA = 10057;
constexpr int MAXREDIRS = 68;
constexpr int CAINFO = 10065;
constexpr int NOSIGNAL = 99;
constexpr int QUICK_EXIT = 322;         // libcurl 7.87; an older one says no, and no harm
constexpr int WRITEFUNCTION = 20011;
constexpr int XFERINFOFUNCTION = 20219;
constexpr int RESPONSE_CODE = 0x200002;
constexpr long GLOBAL_DEFAULT = 3;

template <typename F>
bool find(void* library, const char* name, F& f)
{
    f = reinterpret_cast<F>(dlsym(library, name));
    return f != nullptr;
}

// Loaded once, and nullptr when there is none.
const Curl* curl()
{
    static const Curl* const found = []() -> const Curl* {
        void* library = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"})
        {
            if (library == nullptr) library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        }
        static Curl c;
        if (library == nullptr || !find(library, "curl_global_init", c.globalInit)
            || !find(library, "curl_easy_init", c.init) || !find(library, "curl_easy_setopt", c.setopt)
            || !find(library, "curl_easy_perform", c.perform) || !find(library, "curl_easy_getinfo", c.getinfo)
            || !find(library, "curl_easy_strerror", c.error) || !find(library, "curl_easy_cleanup", c.cleanup)
            || !find(library, "curl_slist_append", c.append) || !find(library, "curl_slist_free_all", c.freeList)
            || c.globalInit(GLOBAL_DEFAULT) != 0)
            return nullptr;
        return &c;
    }();
    return found;
}

// libcurl knows its certificates' place from the system it was built on.
// The AppImage's is Ubuntu's, and other Linuxes keep them elsewhere.
std::string certificates()
{
    wxString file;
    if (wxGetEnv("SSL_CERT_FILE", &file) && !file.empty()) return std::string(file.utf8_str());
    const char* const places[] = {
        "/etc/ssl/certs/ca-certificates.crt",                   // Debian, Ubuntu, Arch
        "/etc/pki/tls/certs/ca-bundle.crt",                     // Fedora
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",    // Fedora, later
        "/etc/ssl/ca-bundle.pem",                               // openSUSE
        "/etc/ssl/cert.pem",                                    // Alpine
    };
    for (const char* place : places)
    {
        if (wxFileExists(place)) return place;
    }
    return std::string();
}

// One page, shared by the window and the thread that fetches it.
struct Job
{
    std::string url;
    std::string certificates;
    std::atomic<bool> stop{false};
    std::string body;
    std::mutex guard;
    std::condition_variable ending;
    bool ended = false;
};

size_t onBody(char* data, size_t size, size_t count, void* to)
{
    auto* job = static_cast<Job*>(to);
    if (job->body.size() + size * count > MOST_BYTES) return 0;
    job->body.append(data, size * count);
    return size * count;
}

// Called about once a second at least, and more while bytes come.
int onProgress(void* of, int64_t, int64_t, int64_t, int64_t)
{
    return static_cast<Job*>(of)->stop ? 1 : 0;
}

// On the thread: the HTTP status, or 0 and why.
int fetch(const Curl& c, Job& job, std::string& error)
{
    void* handle = c.init();
    if (handle == nullptr)
    {
        error = "libcurl wouldn't start";
        return 0;
    }
    void* headers = nullptr;
    for (const std::string& line : {std::string("User-Agent: Ragtime/") + ragtime::versionString(),
                                    std::string("Accept: ") + JSON_TYPE, std::string("X-GitHub-Api-Version: 2022-11-28")})
        headers = c.append(headers, line.c_str());
    c.setopt(handle, URL, job.url.c_str());
    c.setopt(handle, HTTPHEADER, headers);
    c.setopt(handle, TIMEOUT, (long)(TIMEOUT_MS / 1000));
    c.setopt(handle, NOSIGNAL, 1L);
    c.setopt(handle, FOLLOWLOCATION, 1L);
    c.setopt(handle, MAXREDIRS, 5L);
    // Never waits for a name still being looked up.
    c.setopt(handle, QUICK_EXIT, 1L);
    if (!job.certificates.empty()) c.setopt(handle, CAINFO, job.certificates.c_str());
    c.setopt(handle, WRITEFUNCTION, &onBody);
    c.setopt(handle, WRITEDATA, &job);
    c.setopt(handle, NOPROGRESS, 0L);
    c.setopt(handle, XFERINFOFUNCTION, &onProgress);
    c.setopt(handle, XFERINFODATA, &job);
    const int result = c.perform(handle);
    long status = 0;
    if (result == 0)
        c.getinfo(handle, RESPONSE_CODE, &status);
    else
        error = c.error(result);
    c.cleanup(handle);
    c.freeList(headers);
    return (int)status;
}

} // namespace

// Takes what the thread fetched back to the window's own. Never deleted,
// so a thread that ends late always finds it; it only forgets who it
// reports to. One is made for a run of Ragtime.
struct UpdateFetcher::Relay : public wxEvtHandler
{
    UpdateFetcher* owner = nullptr;
    std::shared_ptr<Job> job;

    void start(const std::string& url)
    {
        job = std::make_shared<Job>();
        job->url = url;
        job->certificates = certificates();
        const Curl* c = curl();
        if (c == nullptr)
        {
            job->ended = true;
            CallAfter([this, was = job]() { ended(was, 0, "no libcurl on this computer"); });
            return;
        }
        try
        {
            std::thread([this, c, mine = job]() {
                std::string error;
                const int status = fetch(*c, *mine, error);
                CallAfter([this, mine, status, error]() { ended(mine, status, error); });
                std::lock_guard<std::mutex> lock(mine->guard);
                mine->ended = true;
                mine->ending.notify_all();
            }).detach();
        }
        catch (const std::exception&)
        {
            job->ended = true;
            CallAfter([this, was = job]() { ended(was, 0, "no thread to fetch with"); });
        }
    }

    void stop()
    {
        if (job) job->stop = true;
        job.reset();
    }

    // Ragtime is closing: the thread is given a moment to put its
    // connection away, which it does as soon as it sees the stop.
    void quit()
    {
        std::shared_ptr<Job> last = job;
        stop();
        if (!last) return;
        std::unique_lock<std::mutex> lock(last->guard);
        last->ending.wait_for(lock, std::chrono::milliseconds(1500), [&last]() { return last->ended; });
    }

    void ended(const std::shared_ptr<Job>& which, int status, const std::string& error)
    {
        // One stopped since is late news.
        if (owner == nullptr || which != job) return;
        job.reset();
        owner->finish(status, which->body, error);
    }
};

#elif wxUSE_WEBREQUEST

// The requests' event handler. wxWebRequest reports to it from a thread of
// its own on Windows, and again after a Cancel(), so it must outlive every
// request: it is never deleted, and only forgets who it reports to. One is
// made for a run of Ragtime.
struct UpdateFetcher::Relay : public wxEvtHandler
{
    UpdateFetcher* owner = nullptr;
    wxWebRequest request;
    int id = 0;         // the newest request's; what an older one says is late news

    Relay() { Bind(wxEVT_WEBREQUEST_STATE, &Relay::onState, this); }

    void start(const std::string& address)
    {
        const wxString url = wxString::FromUTF8(address);
        request = wxWebSession::GetDefault().CreateRequest(this, url, ++id);
        if (!request.IsOk())
        {
            CallAfter([this, was = id]() {
                if (owner != nullptr && was == id) owner->finish(0, "", "no way to fetch pages here");
            });
            return;
        }
        request.SetHeader("User-Agent", wxString("Ragtime/") + ragtime::versionString());
        request.SetHeader("Accept", JSON_TYPE);
        request.SetHeader("X-GitHub-Api-Version", "2022-11-28");
        request.Start();
    }

    void stop()
    {
        id++;
        if (request.IsOk() && request.GetState() == wxWebRequest::State_Active) request.Cancel();
        request = wxWebRequest();
    }

    void quit() { stop(); }

    void onState(wxWebRequestEvent& e)
    {
        if (owner == nullptr || e.GetId() != id) return;
        const wxWebResponse& response = e.GetResponse();
        const int status = response.IsOk() ? response.GetStatus() : 0;
        std::string body;
        switch (e.GetState())
        {
            case wxWebRequest::State_Completed:
                if (wxInputStream* in = response.GetStream())
                {
                    char part[16 * 1024];
                    while (body.size() < MOST_BYTES && in->Read(part, sizeof part).LastRead() > 0)
                        body.append(part, in->LastRead());
                }
                request = wxWebRequest();
                owner->finish(status, body, "");
                break;
            case wxWebRequest::State_Unauthorized:
                // A proxy that wants a password: nobody is asked for one.
                stop();
                owner->finish(0, "", "a proxy asks for a password");
                break;
            case wxWebRequest::State_Failed:
            case wxWebRequest::State_Cancelled:
            {
                std::string why(e.GetErrorDescription().utf8_str());
                request = wxWebRequest();
                owner->finish(status, "", why.empty() ? "stopped" : why);
                break;
            }
            default:
                break;
        }
    }
};

#else

// A wxWidgets built with no wxWebRequest: every check fails.
struct UpdateFetcher::Relay : public wxEvtHandler
{
    UpdateFetcher* owner = nullptr;
    int id = 0;

    void start(const std::string&)
    {
        CallAfter([this, was = ++id]() {
            if (owner != nullptr && was == id) owner->finish(0, "", "this wxWidgets can't fetch pages");
        });
    }
    void stop() { id++; }
    void quit() { stop(); }
};

#endif

UpdateFetcher::UpdateFetcher(Done done)
    : done_(std::move(done))
    , relay_(new Relay)
{
    relay_->owner = this;
    timeout_.Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
        relay_->stop();
        finish(0, "", "no answer in time");
    });
}

UpdateFetcher::~UpdateFetcher()
{
    relay_->owner = nullptr;
    if (busy_) relay_->quit();
}

void UpdateFetcher::start(const std::string& url)
{
    stop();
    busy_ = true;
    timeout_.StartOnce(TIMEOUT_MS + 2000);
    relay_->start(url);
}

void UpdateFetcher::stop()
{
    timeout_.Stop();
    if (!busy_) return;
    busy_ = false;
    relay_->stop();
}

void UpdateFetcher::finish(int status, const std::string& body, const std::string& error)
{
    if (!busy_) return;
    busy_ = false;
    timeout_.Stop();
    done_(status, body, error);
}
