#include "BuildInfo.h"

#include "RagtimeCommit.h"
#include "ragtime/Version.h"

ragtime::update::Build thisBuild()
{
    using ragtime::update::Platform;
    ragtime::update::Build build;
    build.version = ragtime::versionString();
    build.commit = RAGTIME_COMMIT;
    build.onMain = RAGTIME_COMMIT_ON_MAIN;
#ifdef RAGTIME_RELEASE_BUILD
    build.release = true;
#endif
#if defined(__x86_64__) && defined(_WIN32)
    build.platform = Platform::WindowsX64;
#elif defined(__x86_64__) && defined(__APPLE__)
    build.platform = Platform::MacX64;
#elif defined(__aarch64__) && defined(__APPLE__)
    build.platform = Platform::MacArm64;
#elif defined(__x86_64__) && defined(__linux__)
    build.platform = Platform::LinuxX64;
#else
    build.platform = Platform::Other;
#endif
    return build;
}
