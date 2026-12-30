// The build's commit and version (build_stamp.h).

#include "build_stamp.h"

#if __has_include("build_info.h")
#include "build_info.h"  // STARDRAFT_COMMIT, STARDRAFT_COMMIT_TIME: written on each build (cmake/build_info.cmake)
#endif
#ifndef STARDRAFT_COMMIT
#define STARDRAFT_COMMIT "unknown"
#endif
#ifndef STARDRAFT_COMMIT_TIME
#define STARDRAFT_COMMIT_TIME 0  // (no git: unknown)
#endif
#ifndef STARDRAFT_VERSION_NAME  // (CMakeLists.txt gives these to this file only)
#define STARDRAFT_VERSION_NAME "dev"
#endif
#ifndef STARDRAFT_PUBLIC_BUILD
#define STARDRAFT_PUBLIC_BUILD 0
#endif
#ifndef STARDRAFT_FEATURES_1_0
#define STARDRAFT_FEATURES_1_0 1
#endif

namespace stardraft {

const char* buildCommit() { return STARDRAFT_COMMIT; }
long long buildCommitTime() { return (long long)STARDRAFT_COMMIT_TIME; }
const char* buildVersion() { return STARDRAFT_VERSION_NAME; }
bool publicBuild() { return STARDRAFT_PUBLIC_BUILD != 0; }
bool buildHasFeatures10() { return STARDRAFT_FEATURES_1_0 != 0; }

}  // namespace stardraft
