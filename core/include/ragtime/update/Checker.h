// The update checker: asks GitHub whether there is something newer than
// this copy of Ragtime, and than the Data2G it is connected to. No
// sockets: next() says what to fetch and answered() takes what came back
// (app/src/UpdateFetcher does the fetching).
//
// A release build is told of a newer release. One built from the source is
// told when main on GitHub has commits it lacks: not merely when main's
// hash differs, since a copy may sit on a branch or ahead of main. Data2G
// gives its version and no commit, so it is held against its releases.
#ifndef RAGTIME_UPDATE_CHECKER_H
#define RAGTIME_UPDATE_CHECKER_H

#include <cstdint>
#include <optional>
#include <string>

namespace ragtime::update
{

// "1.0.1", "v1.0.0-pre", "1.0.0-beta4".
struct Version
{
    int major = 0;
    int minor = 0;
    int patch = 0;
    std::string pre;    // "beta4"; empty for a release
};
std::optional<Version> parseVersion(const std::string& text);
// Below zero when a is older than b, 0 the same, above zero newer. A
// pre-release comes before its release, and beta4 before beta10.
int compareVersions(const Version& a, const Version& b);
// "1.0.5" from data2g-host's answer to VERSION, "Data2G 1.0.5"; nothing
// for another modem's.
std::optional<std::string> data2gVersion(const std::string& answer);

// What a release's files are for. Other has none: it gets the release's
// page.
enum class Platform
{
    Other,
    LinuxX64,
    WindowsX64,
    MacArm64,
    MacX64,
};

// This copy.
struct Build
{
    std::string version;    // "1.0.1"
    std::string commit;     // the full hash it was built from, or empty
    // The newest of its commits that was on main when it was built, for a
    // commit GitHub has never seen; or empty.
    std::string onMain;
    bool release = false;   // made by packaging/, not by hand from the source
    Platform platform = Platform::Other;
};

// Something newer.
struct Offer
{
    enum class Kind
    {
        Release,    // of Ragtime
        Main,       // commits on Ragtime's main
        Data2G,     // a release of Data2G
    } kind = Kind::Release;
    std::string id;         // what skipping it remembers: the version, or main's hash
    std::string yours;      // the version here, or a short hash
    std::string theirs;
    int commits = 0;        // Main: how many this copy lacks
    std::string page;       // the release's page, or the list of commits
    std::string download;   // the file for this computer; empty: none, see page
    std::string file;       // and its name
};

constexpr uint64_t CHECK_EVERY_MS = 24ull * 60 * 60 * 1000;
// After GitHub couldn't be reached or refused. Its limit for a program
// that doesn't sign in, 60 requests an hour for an address, is over by then.
constexpr uint64_t CHECK_RETRY_MS = 60ull * 60 * 1000;

class Checker
{
public:
    explicit Checker(Build build);

    const Build& build() const { return build_; }

    // The host's answer to VERSION, or empty while none is connected.
    void setData2G(const std::string& answer);
    // Everything is due at once (Help > Check for updates).
    void checkNow();

    // What to fetch now, if anything: a path after https://api.github.com,
    // whose answer is a little JSON. One at a time, so nothing until the
    // last was answered or failed. Times are the clock's, in ms.
    std::optional<std::string> next(uint64_t nowMs);
    void answered(const std::string& body, uint64_t nowMs);
    // status: the HTTP status, or 0 when nothing came back.
    void failed(int status, uint64_t nowMs);

    // Nothing is being asked and nothing more is due.
    bool idle(uint64_t nowMs) const;

    // What is newer, as last found; nothing while all is up to date, or
    // not known.
    const std::optional<Offer>& ragtime() const { return ragtime_.offer; }
    std::optional<Offer> data2g() const;
    // Whether the last check came to an answer.
    bool ragtimeKnown() const { return ragtime_.known; }
    bool data2gKnown() const { return !host_.empty() && data2g_.known; }
    // The host's version, when it is a Data2G.
    const std::string& data2gHost() const { return host_; }
    // Held against the releases alone: a source build that doesn't know
    // its commit, or whose commits GitHub doesn't.
    bool releasesOnly() const { return releasesOnly_; }

private:
    enum class Step
    {
        None,
        Release,            // Ragtime's latest release
        ReleaseCompare,     // is a test build of the same version older than it?
        Head,               // main's hash
        Compare,            // what main has that this copy lacks
        Data2G,             // Data2G's latest release
    };
    struct Product
    {
        uint64_t dueMs = 0;
        bool known = false;
        std::optional<Offer> offer;
    };

    void onRelease(const std::string& body, uint64_t nowMs);
    void onCompare(const std::string& body, uint64_t nowMs);
    void finish(Product& product, std::optional<Offer> offer, uint64_t nowMs);
    void retry(Product& product, uint64_t nowMs);
    static bool due(const Product& product, uint64_t nowMs);

    Build build_;
    std::string host_;      // Data2G's version, "1.0.1"
    std::string latest_;    // Data2G's newest release
    std::string latestTag_;
    Product ragtime_;
    Product data2g_;
    Step step_ = Step::None;
    bool asking_ = false;
    bool releasesOnly_ = false;
    std::string base_;      // the commit compared
    std::string head_;      // with this one
    std::optional<Offer> pending_;  // ReleaseCompare: offered if it is newer
};

} // namespace ragtime::update

#endif
