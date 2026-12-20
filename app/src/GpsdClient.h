#ifndef RAGTIME_GPSD_CLIENT_H
#define RAGTIME_GPSD_CLIENT_H

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <wx/event.h>
#include <wx/timer.h>

#include "ragtime/globus/Globe.h"

// A one-shot client for gpsd's JSON stream: one position ask, not a
// standing connection. Ragtime never starts gpsd; the operator runs it.
class GpsdClient : public wxEvtHandler
{
public:
    // Called exactly once on success or failure: with a fix and empty why,
    // or an empty fix and a reason.
    using Done = std::function<void(const ragtime::globus::LatLon& fix, const std::string& why)>;

    explicit GpsdClient(Done done);
    ~GpsdClient() override;

    void start(const std::string& host, int port);
    void stop();

private:
    struct Job
    {
        std::thread thread;
        std::atomic<bool> cancel{false};
        std::atomic<bool> finished{false};
        std::mutex lock;
        ragtime::globus::LatLon fix;
        std::string why;
    };

    static void run(Job& job, const std::string& host, int port);
    void watch();
    void finish(const ragtime::globus::LatLon& fix, const std::string& why);

    Done done_;
    wxTimer timer_;
    std::unique_ptr<Job> job_;
};

#endif
