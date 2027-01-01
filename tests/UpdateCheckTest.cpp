// The update checker's engine (update/Checker.h) against GitHub's answers,
// cut to the parts it reads.
#include "Check.h"
#include "ragtime/update/Checker.h"

#include <string>

using namespace ragtime::update;

namespace
{

const std::string MINE(40, 'a');
const std::string BASE(40, 'b');
const std::string HEAD(40, 'c');
constexpr uint64_t NOW = 1'800'000'000'000ull;
constexpr const char* RAGTIME_LATEST = "/repos/baitisj/ragtime/releases/latest";
constexpr const char* DATA2G_LATEST = "/repos/arodland/Data2G/releases/latest";

int order(const std::string& a, const std::string& b)
{
    return compareVersions(*parseVersion(a), *parseVersion(b));
}

std::string release(const std::string& version, const std::string& hash)
{
    std::string head = "Ragtime-" + version + "-" + hash;
    return "{\"tag_name\":\"v" + version + "\",\"draft\":false,\"prerelease\":false,\"assets\":[{\"name\":\"Raggety-0.2.0-b6-" + hash + "-arm64-debug.apk\"},{\"name\":\"" + head
           + "-macos-arm64.zip\"},{\"name\":\"" + head + "-macos-x86_64.zip\"},{\"name\":\"" + head
           + "-windows-x86_64.zip\"},{\"name\":\"" + head + "-x86_64.AppImage\"},{\"name\":\"SHA256SUMS-" + version
           + "\"}]}";
}

std::string compared(int ahead, int behind)
{
    return "{\"status\":\"x\",\"ahead_by\":" + std::to_string(ahead) + ",\"behind_by\":" + std::to_string(behind)
           + ",\"commits\":[]}";
}

Build released(Platform platform = Platform::LinuxX64)
{
    Build b;
    b.version = "1.0.1";
    b.commit = MINE;
    b.release = true;
    b.platform = platform;
    return b;
}

Build fromSource()
{
    Build b = released();
    b.release = false;
    b.onMain = BASE;
    return b;
}

std::string ask(Checker& checker, uint64_t now = NOW)
{
    return checker.next(now).value_or(std::string());
}

std::string mainAt(const std::string& hash)
{
    return "{\"ref\":\"refs/heads/main\",\"object\":{\"sha\":\"" + hash + "\",\"type\":\"commit\"}}";
}

void testVersions()
{
    CHECK(!parseVersion(""));
    CHECK(!parseVersion("1.0"));
    CHECK(!parseVersion("1.0.x"));
    CHECK(!parseVersion("1.0.1-"));
    CHECK(!parseVersion("nightly"));
    CHECK(!parseVersion("1.0.99999999999"));
    CHECK_EQ(parseVersion("v1.0.0-beta4")->pre, std::string("beta4"));
    CHECK(order("1.0.1", "v1.0.1") == 0);
    CHECK(order("1.0.1+g1234", "1.0.1") == 0);
    // Data2G's, in the order they came out.
    const char* const tags[] = {"v0.5.3",       "v0.6.0",        "v0.6.2",     "v1.0.0-beta1", "v1.0.0-beta4",
                                "v1.0.0-beta10", "v1.0.0-rc1",   "v1.0.0",     "v1.0.5",       "v1.0.10",
                                "v1.1.0",       "v2.0.0-pre"};
    for (size_t i = 0; i + 1 < sizeof tags / sizeof tags[0]; i++)
    {
        CHECK(order(tags[i], tags[i + 1]) < 0);
        CHECK(order(tags[i + 1], tags[i]) > 0);
    }

    CHECK_EQ(data2gVersion("Data2G 1.0.5").value_or(""), std::string("1.0.5"));
    CHECK_EQ(data2gVersion("Data2G 1.0.0-rc1").value_or(""), std::string("1.0.0-rc1"));
    CHECK(!data2gVersion("IONHF 1.2.0"));
    CHECK(!data2gVersion("Data2G"));
    CHECK(!data2gVersion(""));
}

void testRelease()
{
    Checker checker(released());
    CHECK(!checker.idle(NOW));
    CHECK_EQ(ask(checker), std::string(RAGTIME_LATEST));
    // One at a time.
    CHECK(!checker.next(NOW));
    CHECK(!checker.idle(NOW));
    checker.answered(release("1.0.2", "1234567"), NOW);
    CHECK(checker.idle(NOW));
    CHECK(checker.ragtimeKnown());
    CHECK(checker.ragtime().has_value());
    const Offer& offer = *checker.ragtime();
    CHECK(offer.kind == Offer::Kind::Release);
    CHECK_EQ(offer.id, std::string("1.0.2"));
    CHECK_EQ(offer.yours, std::string("1.0.1"));
    CHECK_EQ(offer.file, std::string("Ragtime-1.0.2-1234567-x86_64.AppImage"));
    CHECK_EQ(offer.download, std::string("https://github.com/baitisj/ragtime/releases/download/v1.0.2/"
                                         "Ragtime-1.0.2-1234567-x86_64.AppImage"));
    CHECK_EQ(offer.page, std::string("https://github.com/baitisj/ragtime/releases/tag/v1.0.2"));
    // Once a day, and the operator can ask sooner.
    CHECK(ask(checker, NOW + CHECK_EVERY_MS - 1).empty());
    CHECK_EQ(ask(checker, NOW + CHECK_EVERY_MS), std::string(RAGTIME_LATEST));
    checker.answered(release("1.0.2", "1234567"), NOW + CHECK_EVERY_MS);
    checker.checkNow();
    CHECK_EQ(ask(checker, NOW + CHECK_EVERY_MS + 1), std::string(RAGTIME_LATEST));
}

void testPlatforms()
{
    auto file = [](Platform platform) {
        Checker checker(released(platform));
        ask(checker);
        checker.answered(release("1.1.0", "1234567"), NOW);
        return checker.ragtime() ? checker.ragtime()->file : std::string("no offer");
    };
    CHECK_EQ(file(Platform::WindowsX64), std::string("Ragtime-1.1.0-1234567-windows-x86_64.zip"));
    CHECK_EQ(file(Platform::MacArm64), std::string("Ragtime-1.1.0-1234567-macos-arm64.zip"));
    CHECK_EQ(file(Platform::MacX64), std::string("Ragtime-1.1.0-1234567-macos-x86_64.zip"));
    CHECK_EQ(file(Platform::Other), std::string());
}

void testNoRelease()
{
    // The release itself.
    Build b = released();
    b.commit = "1234567" + std::string(33, '0');
    Checker same(b);
    ask(same);
    same.answered(release("1.0.1", "1234567"), NOW);
    CHECK(same.ragtimeKnown() && !same.ragtime());

    // Newer than the newest: a build of the next one.
    b.version = "1.1.0";
    Checker newer(b);
    ask(newer);
    newer.answered(release("1.0.1", "1234567"), NOW);
    CHECK(newer.ragtimeKnown() && !newer.ragtime());

    // A pre-release is told of its release.
    b.version = "1.0.1-pre";
    Checker pre(b);
    ask(pre);
    pre.answered(release("1.0.1", "1234567"), NOW);
    CHECK(pre.ragtime().has_value());

    // Never a pre-release, a draft, or an odd name.
    for (const std::string& body :
         {std::string("{\"tag_name\":\"v1.0.2\",\"prerelease\":true}"),
          std::string("{\"tag_name\":\"v1.0.2\",\"draft\":true}"), std::string("{\"tag_name\":\"v1.0.2/../x\"}"),
          std::string("{\"tag_name\":\"latest\"}"), std::string("<html>Sign in to the hotel</html>"), std::string()})
    {
        Checker odd(released());
        ask(odd);
        odd.answered(body, NOW);
        CHECK(!odd.ragtime());
    }
}

void testTestBuild()
{
    // Packaged at the release's version from another commit: older, then not.
    for (int ahead : {3, 0})
    {
        Checker checker(released());
        ask(checker);
        checker.answered(release("1.0.1", "1234567"), NOW);
        CHECK_EQ(ask(checker), "/repos/baitisj/ragtime/compare/" + MINE + "...1234567?per_page=1&page=2");
        checker.answered(compared(ahead, 2), NOW);
        CHECK(checker.idle(NOW));
        CHECK_EQ(checker.ragtime().has_value(), ahead > 0);
        if (checker.ragtime()) CHECK_EQ(checker.ragtime()->yours, std::string("1.0.1 (aaaaaaa)"));
    }
    Checker unpushed(released());
    ask(unpushed);
    unpushed.answered(release("1.0.1", "1234567"), NOW);
    ask(unpushed);
    unpushed.failed(404, NOW);
    CHECK(unpushed.ragtimeKnown() && !unpushed.ragtime());
}

void testMain()
{
    // At main's head: one small answer and no more.
    Checker same(fromSource());
    CHECK_EQ(ask(same), std::string("/repos/baitisj/ragtime/git/ref/heads/main"));
    same.answered(mainAt(MINE), NOW);
    CHECK(same.idle(NOW) && same.ragtimeKnown() && !same.ragtime());

    // Behind it.
    Checker behind(fromSource());
    ask(behind);
    behind.answered(mainAt(HEAD), NOW);
    CHECK_EQ(ask(behind), "/repos/baitisj/ragtime/compare/" + MINE + "..." + HEAD + "?per_page=1&page=2");
    behind.answered(compared(22, 0), NOW);
    CHECK(behind.ragtime().has_value());
    CHECK(behind.ragtime()->kind == Offer::Kind::Main);
    CHECK_EQ(behind.ragtime()->commits, 22);
    CHECK_EQ(behind.ragtime()->id, HEAD);
    CHECK_EQ(behind.ragtime()->yours, std::string("aaaaaaa"));
    CHECK_EQ(behind.ragtime()->page, std::string("https://github.com/baitisj/ragtime/compare/aaaaaaa...ccccccc"));

    // A branch with work of its own: the hashes differ, and main has
    // nothing it lacks; then main moves on.
    Checker branch(fromSource());
    ask(branch);
    branch.answered(mainAt(HEAD), NOW);
    ask(branch);
    branch.answered(compared(0, 5), NOW);
    CHECK(branch.ragtimeKnown() && !branch.ragtime());
    branch.checkNow();
    ask(branch);
    branch.answered(mainAt(HEAD), NOW);
    ask(branch);
    branch.answered(compared(1, 5), NOW);
    CHECK(branch.ragtime().has_value());
}

void testUnpushed()
{
    // Commits GitHub has never seen: from the newest of them main had.
    Checker checker(fromSource());
    ask(checker);
    checker.answered(mainAt(HEAD), NOW);
    ask(checker);
    checker.failed(404, NOW);
    CHECK_EQ(ask(checker), "/repos/baitisj/ragtime/compare/" + BASE + "..." + HEAD + "?per_page=1&page=2");
    checker.answered(compared(4, 0), NOW);
    CHECK(checker.ragtime().has_value());
    CHECK_EQ(checker.ragtime()->yours, std::string("aaaaaaa"));
    CHECK_EQ(checker.ragtime()->page, std::string("https://github.com/baitisj/ragtime/compare/bbbbbbb...ccccccc"));

    // On top of main as it stands.
    checker.checkNow();
    ask(checker);
    checker.answered(mainAt(BASE), NOW);
    CHECK(checker.idle(NOW) && !checker.ragtime());

    // Nor that one: the releases.
    checker.checkNow();
    ask(checker);
    checker.answered(mainAt(HEAD), NOW);
    ask(checker);
    checker.failed(404, NOW);
    ask(checker);
    checker.failed(404, NOW);
    CHECK(checker.releasesOnly());
    CHECK_EQ(ask(checker), std::string(RAGTIME_LATEST));
    checker.answered(release("1.0.1", "1234567"), NOW);
    CHECK(checker.ragtimeKnown() && !checker.ragtime());

    // A copy that knows no commit.
    Build b = fromSource();
    b.commit = b.onMain = "";
    Checker unknown(b);
    CHECK_EQ(ask(unknown), std::string(RAGTIME_LATEST));
    CHECK(unknown.releasesOnly());
    unknown.answered(release("1.0.2", "1234567"), NOW);
    CHECK(unknown.ragtime().has_value());
}

void testFailures()
{
    Checker checker(released());
    ask(checker);
    checker.answered(release("1.0.2", "1234567"), NOW);
    // Off the internet, or over GitHub's limit: again in an hour, and what
    // was found stands.
    uint64_t now = NOW + CHECK_EVERY_MS;
    for (int status : {0, 403, 429, 500})
    {
        CHECK(!ask(checker, now).empty());
        checker.failed(status, now);
        CHECK(!checker.ragtimeKnown());
        CHECK(checker.ragtime().has_value());
        CHECK(ask(checker, now + CHECK_RETRY_MS - 1).empty());
        now += CHECK_RETRY_MS;
    }
    // A clock put back.
    CHECK_EQ(ask(checker, NOW - 400ull * CHECK_EVERY_MS), std::string(RAGTIME_LATEST));
    // Late news after the end is nothing.
    checker.failed(0, NOW);
    checker.failed(0, NOW);
    checker.answered("x", NOW);

    Checker source(fromSource());
    ask(source);
    source.answered("<html>", NOW);
    CHECK(!source.ragtimeKnown());
    CHECK(source.idle(NOW));
    source.checkNow();
    ask(source);
    source.answered(mainAt(HEAD), NOW);
    ask(source);
    source.failed(403, NOW);
    CHECK(!source.ragtimeKnown() && source.idle(NOW));
}

void testData2G()
{
    Checker checker(released());
    ask(checker);
    checker.answered(release("1.0.1", "aaaaaaa"), NOW);
    // None connected, or another modem: nothing is asked.
    CHECK(checker.idle(NOW));
    checker.setData2G("IONHF 1.0.0");
    CHECK(checker.idle(NOW));
    CHECK(!checker.data2g());
    checker.setData2G("Data2G 1.0.1");
    CHECK(!checker.idle(NOW));
    CHECK_EQ(ask(checker), std::string(DATA2G_LATEST));
    checker.answered("{\"tag_name\":\"v1.0.5\",\"assets\":[]}", NOW);
    CHECK(checker.data2g().has_value());
    CHECK(checker.data2g()->kind == Offer::Kind::Data2G);
    CHECK_EQ(checker.data2g()->yours, std::string("1.0.1"));
    CHECK_EQ(checker.data2g()->theirs, std::string("1.0.5"));
    CHECK_EQ(checker.data2g()->page, std::string("https://github.com/arodland/Data2G/releases/tag/v1.0.5"));
    CHECK(checker.data2g()->download.empty());
    // Gone, and back updated: no need to ask again.
    checker.setData2G("");
    CHECK(!checker.data2g());
    CHECK(!checker.data2gKnown());
    checker.setData2G("Data2G 1.0.5");
    CHECK(checker.idle(NOW));
    CHECK(!checker.data2g());
    CHECK(checker.data2gKnown());
    checker.setData2G("Data2G 1.1.0-beta1");
    CHECK(!checker.data2g());
}

} // namespace

int main()
{
    testVersions();
    testRelease();
    testPlatforms();
    testNoRelease();
    testTestBuild();
    testMain();
    testUnpushed();
    testFailures();
    testData2G();
    return ragtime_test::finish();
}
