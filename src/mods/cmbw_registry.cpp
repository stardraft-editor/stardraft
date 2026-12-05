// Where the Cosmonarchy launchers say they are (src/mods/cmbw.cpp: findInstall), from the Windows registry. In a file
// of its own, so that cmbw.cpp stays without windows.h. Elsewhere: nothing.
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace stardraft::cmbw {

// The text of a registry value ("": none). `user`: HKEY_CURRENT_USER, else HKEY_LOCAL_MACHINE (also its 32-bit view).
// (Crown Launcher's uninstall entry: where its setup put the launcher.)
std::wstring registryText(bool user, const wchar_t* key, const wchar_t* value) {
#ifdef _WIN32
    for (const DWORD view : {DWORD(0), DWORD(RRF_SUBKEY_WOW6432KEY)}) {
        wchar_t buf[1024];
        DWORD size = sizeof buf;
        if (RegGetValueW(user ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ | view, nullptr, buf, &size) == ERROR_SUCCESS)
            return buf;
        if (user) break;
    }
#else
    (void)user, (void)key, (void)value;
#endif
    return {};
}

}  // namespace stardraft::cmbw
