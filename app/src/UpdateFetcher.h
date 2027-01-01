#ifndef RAGTIME_UPDATE_FETCHER_H
#define RAGTIME_UPDATE_FETCHER_H

#include <functional>
#include <string>

#include <wx/event.h>
#include <wx/timer.h>

// One small page at a time over HTTPS, for the update checker, with what
// the system has for it and its certificates: WinHTTP on Windows and
// NSURLSession on the Mac, through wxWebRequest, and libcurl on Linux. All
// of it happens in the background, so a slow network never holds the window.
class UpdateFetcher
{
public:
    // Called once for each start() that isn't stopped, never from inside
    // it. status: the HTTP status, 0 when nothing came back. error: why,
    // for the flight recorder.
    using Done = std::function<void(int status, const std::string& body, const std::string& error)>;

    explicit UpdateFetcher(Done done);
    ~UpdateFetcher();
    UpdateFetcher(const UpdateFetcher&) = delete;
    UpdateFetcher& operator=(const UpdateFetcher&) = delete;

    void start(const std::string& url);
    void stop();
    bool busy() const { return busy_; }

private:
    struct Relay;

    void finish(int status, const std::string& body, const std::string& error);

    Done done_;
    Relay* relay_;      // never deleted: see UpdateFetcher.cpp
    wxTimer timeout_;
    bool busy_ = false;
};

#endif
