// A window that closes while a thread wakes the event loop (SDL_PushEvent from a timer or a worker): on X11, SDL 3.4 sent
// the wakeup to the window itself, and when the window was gone Xlib ended the program (BadWindow, X_SendEvent). The
// change to SDL is in cmake/patch_sdl.cmake. SDL finds Xlib's functions with dlsym, so this program's own dlsym gives it
// an XSendEvent that waits first in a thread, as when the system pauses the thread there: the old SDL then fails at once.
// Needs a display: with no X11 display the test says so and passes (CI: xvfb-run).
#include <SDL3/SDL.h>
#include <dlfcn.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

namespace {
const std::thread::id gMain = std::this_thread::get_id();
int (*gSendEvent)(void*, unsigned long, int, long, void*) = nullptr;
int slowSendEvent(void* display, unsigned long window, int propagate, long mask, void* event) {
    if (std::this_thread::get_id() != gMain) SDL_Delay(5);
    return gSendEvent(display, window, propagate, mask, event);
}
}  // namespace

extern "C" void* dlsym(void* handle, const char* name) noexcept {
    using Find = void* (*)(void*, const char*);
    static const Find find = [] {
        for (const char* version : {"GLIBC_2.34", "GLIBC_2.17", "GLIBC_2.2.5"})  // (glibc 2.34 and newer, arm64, x86-64)
            if (void* f = dlvsym(RTLD_NEXT, "dlsym", version)) return reinterpret_cast<Find>(f);
        std::abort();
    }();
    void* f = find(handle, name);
    if (!f || std::string(name) != "XSendEvent") return f;
    gSendEvent = reinterpret_cast<decltype(gSendEvent)>(f);
    return reinterpret_cast<void*>(&slowSendEvent);
}

int main() {
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "x11", SDL_HINT_OVERRIDE);  // (also when SDL_VIDEODRIVER says offscreen, as in CI)
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("sdl_wakeup_test: no X11 display, not run (%s)\n", SDL_GetError());
        return 0;
    }
    const Uint32 wake = SDL_RegisterEvents(1);
    auto push = [wake] {
        SDL_Event e{};
        e.type = wake;
        SDL_PushEvent(&e);
    };

    if (!gSendEvent) return std::printf("sdl_wakeup_test: FAILED, SDL did not ask for XSendEvent\n"), 1;

    // A push from a thread ends a wait.
    SDL_Window* main = SDL_CreateWindow("main", 200, 100, 0);
    if (!main) return std::printf("sdl_wakeup_test: FAILED, no window: %s\n", SDL_GetError()), 1;
    SDL_Event e;
    while (SDL_WaitEventTimeout(&e, 200)) {}
    const Uint64 start = SDL_GetTicks();
    std::thread late([&] { SDL_Delay(100), push(); });
    bool woke = false;
    while (!woke && SDL_WaitEventTimeout(&e, 5000)) woke = e.type == wake;
    late.join();
    const Uint64 took = SDL_GetTicks() - start;
    if (!woke || took > 3000) return std::printf("sdl_wakeup_test: FAILED, the push did not end the wait (%d ms)\n", int(took)), 1;

    // Windows open and close while threads push all the time.
    std::atomic<bool> stop{false};
    std::thread pushers[3];
    for (std::thread& t : pushers)
        t = std::thread([&] {
            while (!stop) push(), SDL_DelayNS(300000);
        });
    int windows = 0;
    for (const Uint64 end = SDL_GetTicks() + 3000; SDL_GetTicks() < end; ++windows) {
        SDL_Window* w = SDL_CreateWindow("dialog", 100, 50, SDL_WINDOW_BORDERLESS);
        if (!w) break;
        // Each wait ends by a push or by its time, so that some windows go just as a thread is about to wake them.
        for (int k = 0; k < 4; ++k) SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST), SDL_WaitEventTimeout(&e, 1);
        SDL_DestroyWindow(w);
    }
    stop = true;
    for (std::thread& t : pushers) t.join();
    SDL_DestroyWindow(main);
    SDL_Quit();
    std::printf("sdl_wakeup_test: passed (%d windows)\n", windows);
    return 0;
}
