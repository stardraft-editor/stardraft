@echo off
rem For developers (Windows): the newest StarDraft from this checkout, with one double-click. The first time it sets up the build and
rem makes StarDraft-dev-launcher.exe, which takes the newest commits of master, builds what changed and starts StarDraft
rem (docs/dev/DEVELOPING.md). Not a part of a release.
setlocal
cd /d "%~dp0"
if exist StarDraft-dev-launcher.exe goto start
for %%t in (git cmake) do where %%t >nul 2>nul || (echo %%t is not installed, or not in PATH. See docs\dev\DEVELOPING.md. & pause & exit /b 1)
if not exist build\CMakeCache.txt (
    echo Setting up the build. The first time, this downloads the libraries and takes some minutes.
    echo ^> cmake -S . -B build
    cmake -S . -B build -DFETCHCONTENT_QUIET=OFF -DSTARDRAFT_EXE_NAME=stardraft-testing || (pause & exit /b 1)
)
echo Building the launcher.
echo ^> cmake --build build --config Release --target stardraft_dev
cmake --build build --config Release --target stardraft_dev || (pause & exit /b 1)
:start
start "" StarDraft-dev-launcher.exe %*
