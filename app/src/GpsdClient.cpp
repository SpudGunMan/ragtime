#include "GpsdClient.h"

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace
{

// gpsd is local and trusted, so find the wanted JSON values without a full
// parser. Leave any whitespace around the colon to the protocol reader.
bool numberAfter(const std::string& line, const char* key, double& out)
{
    const std::string needle = std::string("\"") + key + "\"";
    size_t at = line.find(needle);
    if (at == std::string::npos) return false;
    at += needle.size();
    while (at < line.size() && std::isspace((unsigned char)line[at])) ++at;
    if (at >= line.size() || line[at++] != ':') return false;
    while (at < line.size() && std::isspace((unsigned char)line[at])) ++at;
    const char* begin = line.c_str() + at;
    char* end = nullptr;
    const double value = std::strtod(begin, &end);
    if (end == begin) return false;
    out = value;
    return true;
}

bool isTpv(const std::string& line)
{
    const std::string key = "\"class\"";
    size_t at = line.find(key);
    if (at == std::string::npos) return false;
    at += key.size();
    while (at < line.size() && std::isspace((unsigned char)line[at])) ++at;
    if (at >= line.size() || line[at++] != ':') return false;
    while (at < line.size() && std::isspace((unsigned char)line[at])) ++at;
    return line.compare(at, 5, "\"TPV\"") == 0;
}

using Fix = ragtime::globus::LatLon;

int closeSocket(intptr_t fd)
{
#ifdef _WIN32
    return ::closesocket((SOCKET)fd);
#else
    return ::close((int)fd);
#endif
}

void timeoutSocket(intptr_t fd, int milliseconds)
{
#ifdef _WIN32
    DWORD value = (DWORD)milliseconds;
    ::setsockopt((SOCKET)fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&value), sizeof value);
    ::setsockopt((SOCKET)fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&value), sizeof value);
#else
    timeval value{};
    value.tv_sec = milliseconds / 1000;
    value.tv_usec = (milliseconds % 1000) * 1000;
    ::setsockopt((int)fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&value), sizeof value);
    ::setsockopt((int)fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&value), sizeof value);
#endif
}

int socketError()
{
#ifdef _WIN32
    return ::WSAGetLastError();
#else
    return errno;
#endif
}

bool wouldBlock(int error)
{
#ifdef _WIN32
    return error == WSAEWOULDBLOCK || error == WSAETIMEDOUT;
#else
    return error == EAGAIN || error == EWOULDBLOCK || error == ETIMEDOUT;
#endif
}

bool readFix(std::string& buffer, Fix& fix)
{
    size_t at;
    while ((at = buffer.find('\n')) != std::string::npos)
    {
        const std::string line = buffer.substr(0, at);
        buffer.erase(0, at + 1);
        double mode = 0.0;
        double lat = 0.0;
        double lon = 0.0;
        if (!isTpv(line) || !numberAfter(line, "mode", mode) || mode < 2.0 || !numberAfter(line, "lat", lat)
            || !numberAfter(line, "lon", lon) || !std::isfinite(lat) || !std::isfinite(lon) || lat < -90.0
            || lat > 90.0 || lon < -180.0 || lon > 180.0)
            continue;
        fix = {lat, lon};
        return true;
    }
    return false;
}

} // namespace

void GpsdClient::run(Job& job, const std::string& host, int port)
{
    Fix fix;
    std::string why;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons((unsigned short)port);
    if (::inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1)
        why = "gpsd address must be an IPv4 host:port, such as 127.0.0.1:2948";
    else
    {
        intptr_t fd = (intptr_t)::socket(AF_INET, SOCK_STREAM, 0);
        if (fd >= 0) timeoutSocket(fd, 1000);
        const int connected =
            fd < 0 ? -1 : ::connect((int)fd, reinterpret_cast<sockaddr*>(&address), sizeof address);
        const int lastError = connected == 0 ? 0 : socketError();
        if (connected != 0 && fd >= 0)
        {
            closeSocket(fd);
            fd = -1;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        if (fd < 0)
        {
#ifdef _WIN32
            (void)lastError;
            why = "could not connect to gpsd at " + host + ":" + std::to_string(port);
#else
            why = "gpsd " + host + ":" + std::to_string(port) + ": "
                + (lastError == 0 ? std::string("no socket") : std::strerror(lastError));
#endif
        }
        else
        {
            const std::string watch = "?WATCH={\"enable\":true,\"json\":true}\n";
            size_t sent = 0;
            while (!job.cancel && sent < watch.size() && std::chrono::steady_clock::now() < deadline)
            {
                const auto countRaw =
#ifdef MSG_NOSIGNAL
                    ::send((int)fd, watch.data() + sent, watch.size() - sent, MSG_NOSIGNAL);
#else
                    ::send((int)fd, watch.data() + sent, watch.size() - sent, 0);
#endif
                const size_t count = countRaw > 0 ? (size_t)countRaw : 0;
                if (count == 0 && wouldBlock(socketError())) continue;
                if (count == 0)
                {
                    why = "gpsd closed the connection";
                    break;
                }
                sent += count;
            }
            std::string buffer;
            while (!job.cancel && why.empty() && std::chrono::steady_clock::now() < deadline)
            {
                char bytes[512];
                const auto countRaw = ::recv((int)fd, bytes, sizeof bytes, 0);
                const size_t count = countRaw > 0 ? (size_t)countRaw : 0;
                if (count == 0)
                {
                    if (wouldBlock(socketError())) continue;
                    why = "gpsd closed the connection";
                    break;
                }
                buffer.append(bytes, count);
                if (readFix(buffer, fix)) break;
            }
            if (why.empty() && std::chrono::steady_clock::now() >= deadline)
                why = "gpsd did not answer in time";
            closeSocket(fd);
        }
    }
    std::lock_guard<std::mutex> guard(job.lock);
    job.fix = fix;
    job.why = why;
    job.finished = true;
}

GpsdClient::GpsdClient(Done done)
    : done_(std::move(done))
    , timer_(this)
{
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { watch(); });
}

GpsdClient::~GpsdClient()
{
    stop();
}

void GpsdClient::start(const std::string& host, int port)
{
    stop();
    job_ = std::make_unique<Job>();
    Job* job = job_.get();
    job->thread = std::thread([job, host, port] { GpsdClient::run(*job, host, port); });
    timer_.Start(100);
}

void GpsdClient::stop()
{
    timer_.Stop();
    if (job_)
    {
        job_->cancel = true;
        if (job_->thread.joinable()) job_->thread.join();
        job_.reset();
    }
}

void GpsdClient::watch()
{
    if (!job_ || !job_->finished) return;
    timer_.Stop();
    job_->thread.join();
    Fix fix;
    std::string why;
    {
        std::lock_guard<std::mutex> guard(job_->lock);
        fix = job_->fix;
        why = job_->why;
    }
    job_.reset();
    finish(fix, why);
}

void GpsdClient::finish(const ragtime::globus::LatLon& fix, const std::string& why)
{
    done_(fix, why);
}
