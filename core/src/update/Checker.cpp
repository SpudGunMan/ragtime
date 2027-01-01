#include "ragtime/update/Checker.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <utility>
#include <vector>

#include "ragtime/json/Json.h"

namespace ragtime::update
{

namespace
{

constexpr const char* REPO = "baitisj/ragtime";
constexpr const char* DATA2G_REPO = "arodland/Data2G";

bool digit(char c)
{
    return std::isdigit((unsigned char)c) != 0;
}

bool isHash(const std::string& text)
{
    return text.size() == 40
           && std::all_of(text.begin(), text.end(), [](char c) { return std::isxdigit((unsigned char)c) != 0; });
}

std::string shortHash(const std::string& hash)
{
    return hash.substr(0, 7);
}

std::string repoUrl(const char* repo)
{
    return std::string("https://github.com/") + repo;
}

std::string latestPath(const char* repo)
{
    return std::string("/repos/") + repo + "/releases/latest";
}

// The second page, one to a page: the first carries every changed file's
// text, and only the counts are wanted.
std::string comparePath(const std::string& base, const std::string& head)
{
    return std::string("/repos/") + REPO + "/compare/" + base + "..." + head + "?per_page=1&page=2";
}

// What a file's name ends in. Ragtime-1.0.1-3aac0dc-windows-x86_64.zip.
const char* fileEnd(Platform platform)
{
    switch (platform)
    {
        case Platform::LinuxX64:
            return "-x86_64.AppImage";
        case Platform::WindowsX64:
            return "-windows-x86_64.zip";
        case Platform::MacArm64:
            return "-macos-arm64.zip";
        case Platform::MacX64:
            return "-macos-x86_64.zip";
        case Platform::Other:
            break;
    }
    return "";
}

bool endsWith(const std::string& text, const std::string& end)
{
    return text.size() > end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// A name that goes into an address as it is.
bool plainName(const std::string& name)
{
    return !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
        return std::isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_';
    });
}

// The commit in a release's file names, "3aac0dc", or empty.
std::string commitIn(const std::string& file, const std::string& version)
{
    const std::string head = "Ragtime-" + version + "-";
    if (file.compare(0, head.size(), head) != 0) return std::string();
    std::string hash = file.substr(head.size(), file.find('-', head.size()) - head.size());
    bool hex = hash.size() >= 7
               && std::all_of(hash.begin(), hash.end(), [](char c) { return std::isxdigit((unsigned char)c) != 0; });
    return hex ? hash : std::string();
}

struct Release
{
    std::string tag;        // "v1.0.1"
    std::string version;    // "1.0.1"
    std::vector<std::string> files;
};

std::optional<Release> parseRelease(const std::string& body)
{
    json::Value value;
    if (!json::parse(body, value, nullptr) || !value.isObject()) return std::nullopt;
    const std::string* tag = value.stringAt("tag_name");
    if (tag == nullptr || !plainName(*tag) || !parseVersion(*tag)) return std::nullopt;
    // GitHub's latest is neither, but the answer says so itself.
    if (value.boolAt("draft").value_or(false) || value.boolAt("prerelease").value_or(false)) return std::nullopt;
    Release out;
    out.tag = *tag;
    out.version = (*tag)[0] == 'v' ? tag->substr(1) : *tag;
    if (const json::Value* assets = value.arrayAt("assets"))
    {
        for (const json::Value& asset : assets->items)
        {
            const std::string* name = asset.stringAt("name");
            if (name != nullptr && plainName(*name)) out.files.push_back(*name);
        }
    }
    return out;
}

} // namespace

//-------------------------------------------------------------------------
// Versions
//-------------------------------------------------------------------------

std::optional<Version> parseVersion(const std::string& text)
{
    size_t at = !text.empty() && (text[0] == 'v' || text[0] == 'V') ? 1 : 0;
    int parts[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++)
    {
        size_t from = at;
        while (at < text.size() && digit(text[at])) at++;
        if (at == from || at - from > 6) return std::nullopt;
        parts[i] = std::atoi(text.substr(from, at - from).c_str());
        if (i < 2)
        {
            if (at >= text.size() || text[at] != '.') return std::nullopt;
            at++;
        }
    }
    Version out;
    out.major = parts[0];
    out.minor = parts[1];
    out.patch = parts[2];
    if (at == text.size() || text[at] == '+') return out;
    if (text[at] != '-' || at + 1 == text.size()) return std::nullopt;
    out.pre = text.substr(at + 1);
    return out;
}

int compareVersions(const Version& a, const Version& b)
{
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.pre.empty() || b.pre.empty()) return (a.pre.empty() ? 1 : 0) - (b.pre.empty() ? 1 : 0);
    // Runs of digits as numbers, the rest as letters.
    size_t i = 0, j = 0;
    while (i < a.pre.size() && j < b.pre.size())
    {
        if (digit(a.pre[i]) && digit(b.pre[j]))
        {
            size_t endA = i, endB = j;
            while (endA < a.pre.size() && digit(a.pre[endA])) endA++;
            while (endB < b.pre.size() && digit(b.pre[endB])) endB++;
            while (i + 1 < endA && a.pre[i] == '0') i++;
            while (j + 1 < endB && b.pre[j] == '0') j++;
            if (endA - i != endB - j) return endA - i < endB - j ? -1 : 1;
            int order = a.pre.compare(i, endA - i, b.pre, j, endB - j);
            if (order != 0) return order < 0 ? -1 : 1;
            i = endA;
            j = endB;
            continue;
        }
        if (a.pre[i] != b.pre[j]) return a.pre[i] < b.pre[j] ? -1 : 1;
        i++;
        j++;
    }
    return (i < a.pre.size() ? 1 : 0) - (j < b.pre.size() ? 1 : 0);
}

std::optional<std::string> data2gVersion(const std::string& answer)
{
    std::istringstream in(answer);
    std::string word;
    bool named = false;
    while (in >> word)
    {
        if (named && parseVersion(word)) return word;
        if (word == "Data2G") named = true;
    }
    return std::nullopt;
}

//-------------------------------------------------------------------------
// Checker
//-------------------------------------------------------------------------

Checker::Checker(Build build)
    : build_(std::move(build))
{
    if (!isHash(build_.commit)) build_.commit.clear();
    if (!isHash(build_.onMain)) build_.onMain.clear();
}

void Checker::setData2G(const std::string& answer)
{
    host_ = data2gVersion(answer).value_or(std::string());
}

void Checker::checkNow()
{
    ragtime_.dueMs = 0;
    data2g_.dueMs = 0;
}

bool Checker::due(const Product& product, uint64_t nowMs)
{
    // A clock put back a year leaves nothing waiting for a year.
    return nowMs >= product.dueMs || product.dueMs > nowMs + CHECK_EVERY_MS;
}

bool Checker::idle(uint64_t nowMs) const
{
    return step_ == Step::None && !due(ragtime_, nowMs) && (host_.empty() || !due(data2g_, nowMs));
}

std::optional<std::string> Checker::next(uint64_t nowMs)
{
    if (asking_) return std::nullopt;
    if (step_ == Step::None)
    {
        if (due(ragtime_, nowMs))
        {
            base_ = build_.commit.empty() ? build_.onMain : build_.commit;
            releasesOnly_ = !build_.release && base_.empty();
            step_ = build_.release || releasesOnly_ ? Step::Release : Step::Head;
        }
        else if (!host_.empty() && due(data2g_, nowMs))
            step_ = Step::Data2G;
    }
    switch (step_)
    {
        case Step::None:
            return std::nullopt;
        case Step::Release:
            asking_ = true;
            return latestPath(REPO);
        case Step::Head:
            asking_ = true;
            return std::string("/repos/") + REPO + "/git/ref/heads/main";
        case Step::ReleaseCompare:
        case Step::Compare:
            asking_ = true;
            return comparePath(base_, head_);
        case Step::Data2G:
            asking_ = true;
            return latestPath(DATA2G_REPO);
    }
    return std::nullopt;
}

void Checker::finish(Product& product, std::optional<Offer> offer, uint64_t nowMs)
{
    step_ = Step::None;
    product.known = true;
    product.offer = std::move(offer);
    product.dueMs = nowMs + CHECK_EVERY_MS;
}

void Checker::retry(Product& product, uint64_t nowMs)
{
    // What was found before still stands.
    step_ = Step::None;
    product.known = false;
    product.dueMs = nowMs + CHECK_RETRY_MS;
}

void Checker::answered(const std::string& body, uint64_t nowMs)
{
    if (!asking_) return;
    asking_ = false;
    switch (step_)
    {
        case Step::None:
            break;
        case Step::Release:
            onRelease(body, nowMs);
            break;
        case Step::Head:
        {
            json::Value value;
            std::string head;
            if (json::parse(body, value, nullptr) && value.isObject())
            {
                const json::Value* object = value.objectAt("object");
                const std::string* sha = object == nullptr ? nullptr : object->stringAt("sha");
                if (sha != nullptr) head = *sha;
            }
            // A hotel's sign-in page, say.
            if (!isHash(head))
                retry(ragtime_, nowMs);
            else if (head == build_.commit || head == build_.onMain)
                finish(ragtime_, std::nullopt, nowMs);
            else
            {
                head_ = head;
                step_ = Step::Compare;
            }
            break;
        }
        case Step::ReleaseCompare:
        case Step::Compare:
            onCompare(body, nowMs);
            break;
        case Step::Data2G:
        {
            std::optional<Release> release = parseRelease(body);
            if (!release)
            {
                retry(data2g_, nowMs);
                break;
            }
            latest_ = release->version;
            latestTag_ = release->tag;
            finish(data2g_, std::nullopt, nowMs);
            break;
        }
    }
}

void Checker::onRelease(const std::string& body, uint64_t nowMs)
{
    std::optional<Release> release = parseRelease(body);
    std::optional<Version> mine = parseVersion(build_.version);
    if (!release || !mine)
    {
        retry(ragtime_, nowMs);
        return;
    }
    int order = compareVersions(*parseVersion(release->version), *mine);
    Offer offer;
    offer.kind = Offer::Kind::Release;
    offer.id = release->version;
    offer.yours = build_.version;
    offer.theirs = release->version;
    offer.page = repoUrl(REPO) + "/releases/tag/" + release->tag;
    std::string built;
    const std::string end = fileEnd(build_.platform);
    for (const std::string& file : release->files)
    {
        if (built.empty()) built = commitIn(file, release->version);
        if (!end.empty() && offer.file.empty() && file.compare(0, 8, "Ragtime-") == 0 && endsWith(file, end))
        {
            offer.file = file;
            offer.download = repoUrl(REPO) + "/releases/download/" + release->tag + "/" + file;
        }
    }
    if (order > 0)
    {
        finish(ragtime_, offer, nowMs);
        return;
    }
    // The same version from another commit is a test build of it: offered
    // the release if that has commits it lacks.
    if (order == 0 && build_.release && !build_.commit.empty() && !built.empty()
        && build_.commit.compare(0, built.size(), built) != 0)
    {
        pending_ = offer;
        base_ = build_.commit;
        head_ = built;
        step_ = Step::ReleaseCompare;
        return;
    }
    finish(ragtime_, std::nullopt, nowMs);
}

void Checker::onCompare(const std::string& body, uint64_t nowMs)
{
    json::Value value;
    std::optional<double> ahead;
    if (json::parse(body, value, nullptr) && value.isObject()) ahead = value.numberAt("ahead_by");
    if (!ahead || *ahead < 0 || *ahead > 1e6)
    {
        retry(ragtime_, nowMs);
        return;
    }
    if (*ahead < 1)
    {
        finish(ragtime_, std::nullopt, nowMs);
        return;
    }
    if (step_ == Step::ReleaseCompare)
    {
        pending_->yours += " (" + shortHash(build_.commit) + ")";
        finish(ragtime_, pending_, nowMs);
        return;
    }
    Offer offer;
    offer.kind = Offer::Kind::Main;
    offer.id = head_;
    offer.yours = shortHash(build_.commit.empty() ? base_ : build_.commit);
    offer.theirs = shortHash(head_);
    offer.commits = (int)*ahead;
    offer.page = repoUrl(REPO) + "/compare/" + shortHash(base_) + "..." + shortHash(head_);
    finish(ragtime_, offer, nowMs);
}

void Checker::failed(int status, uint64_t nowMs)
{
    if (!asking_) return;
    asking_ = false;
    const bool unknown = status == 404;
    switch (step_)
    {
        case Step::None:
            break;
        case Step::Data2G:
            retry(data2g_, nowMs);
            break;
        case Step::ReleaseCompare:
            // A test build of commits that were never pushed.
            if (unknown)
                finish(ragtime_, std::nullopt, nowMs);
            else
                retry(ragtime_, nowMs);
            break;
        case Step::Compare:
            // GitHub has never seen this commit: from the last one that was
            // on main, or held against the releases.
            if (!unknown)
                retry(ragtime_, nowMs);
            else if (!build_.onMain.empty() && base_ != build_.onMain)
                base_ = build_.onMain;
            else
            {
                releasesOnly_ = true;
                step_ = Step::Release;
            }
            break;
        case Step::Release:
        case Step::Head:
            retry(ragtime_, nowMs);
            break;
    }
}

std::optional<Offer> Checker::data2g() const
{
    if (host_.empty() || latest_.empty()) return std::nullopt;
    if (compareVersions(*parseVersion(latest_), *parseVersion(host_)) <= 0) return std::nullopt;
    Offer offer;
    offer.kind = Offer::Kind::Data2G;
    offer.id = latest_;
    offer.yours = host_;
    offer.theirs = latest_;
    // Its page has a table of what to take for each system, and the host
    // may run on another computer than this one.
    offer.page = repoUrl(DATA2G_REPO) + "/releases/tag/" + latestTag_;
    return offer;
}

} // namespace ragtime::update
