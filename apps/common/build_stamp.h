#pragma once

// The build's commit, time and version. Only two small files read them (build_info.h, written on each build, __DATE__ and
// __TIME__, and CMakeLists.txt's version): apps/common/build_stamp.cpp and apps/editor/build_time.cpp. The big files (the
// editor's main_sdl.cpp, the CLI's main.cpp) then stay the same after a commit and in an alpha's or a release's build of
// a commit that CI built before, so a compiler cache (sccache and ccache in CI) keeps them.

namespace stardraft {

// The commit of the build, 7 characters ("unknown": a build with no git). apps/common/build_stamp.cpp.
const char* buildCommit();

// The commit's time in seconds since 1970 (0: no git). apps/common/build_stamp.cpp.
long long buildCommitTime();

// The version name ("0.9.9", "0.9.9-alpha.202612290219", "0.9.8-master-ci", "dev"). apps/common/build_stamp.cpp.
const char* buildVersion();

// A public build: a release's or a daily alpha's (CMakeLists.txt publicBuild). apps/common/build_stamp.cpp.
bool publicBuild();

// The build has the features that come with 1.0: a public build from version 1.0, and each build that is not public
// (cmake/features.cmake, docs/spec/shell.md SHL-150). apps/common/build_stamp.cpp.
bool buildHasFeatures10();

// When the editor was built ("Oct 29 2026 14:05:33"). The editor only: apps/editor/build_time.cpp, compiled again after
// a new commit and when a file of apps/editor changes (CMakeLists.txt).
const char* buildTime();

}  // namespace stardraft
