// Windows: whether every video card of the computer has Direct3D 12 at feature level 12_0 (the renderer's Automatic
// tries Direct3D 12 first then: it uses about a third of Vulkan's video memory). The cards whose Direct3D 12 stopped
// the whole computer had feature level 11_0 (0.8.5): they keep Vulkan first. The DLLs load here, so the program
// starts on a Windows without them.
// Direct3D 11 says the feature level first: to ask Direct3D 12 opens the card's Direct3D 12 driver, which may stop the
// whole computer on those old cards by itself (a report of 0.9.9.1: a GeForce GTX 750 Ti). Only a card with 12_0 is asked then.
// `oldGeforce`: the computer's NVIDIA cards are all below 12_0 (it has one or more). Their Vulkan stops the computer too
// (GTX 750 Ti: only WARP starts), so the renderer's Automatic draws with WARP there.
// Without `ask12` (Direct3D 12 is left out) only Direct3D 11 is asked, for `oldGeforce`, and the result is false.
// To ask a card opens its driver (about 100 ms of the start for a fast card). `cards` gets the cards and their driver
// versions when they all have it; with the same text as `known` (an earlier start's `cards`) no card is asked again.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include <d3d11.h>
#include <d3d12.h>
#include <dxgi.h>

namespace stardraft::render {

bool allCardsHaveD3d12FeatureLevel12(const std::string& known, std::string& cards, bool ask12, bool& oldGeforce) {
    cards.clear(), oldGeforce = false;
    HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
    HMODULE d3d11 = LoadLibraryW(L"d3d11.dll");
    HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
    bool all = false;
    using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
    using CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
    const auto createFactory = dxgi ? reinterpret_cast<CreateFactory>(reinterpret_cast<void*>(GetProcAddress(dxgi, "CreateDXGIFactory1"))) : nullptr;
    const auto createDevice = d3d12 ? reinterpret_cast<CreateDevice>(reinterpret_cast<void*>(GetProcAddress(d3d12, "D3D12CreateDevice"))) : nullptr;
    const auto createDevice11 = d3d11 ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(d3d11, "D3D11CreateDevice"))) : nullptr;
    IDXGIFactory1* factory = nullptr;
    if (createFactory && createDevice && createDevice11 && SUCCEEDED(createFactory(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        std::vector<IDXGIAdapter1*> list;  // (not the software devices)
        std::vector<bool> nvidia;          // (each one of `list`)
        std::string now;                   // each card and its driver's version ("": a card did not say)
        bool said = true;
        IDXGIAdapter1* adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                adapter->Release();
                continue;
            }
            list.push_back(adapter);
            nvidia.push_back(desc.VendorId == 0x10DE);
            LARGE_INTEGER version{};
            said = said && SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version));
            char text[96];
            std::snprintf(text, sizeof text, "%04x:%04x:%08x:%02x:%016llx;", desc.VendorId, desc.DeviceId, desc.SubSysId, desc.Revision,
                          static_cast<unsigned long long>(version.QuadPart));
            now += text;
        }
        if (!said) now.clear();
        all = ask12 && !list.empty();
        if (!ask12 || now.empty() || now != known) {
            // (no device is given back: null pointers ask only whether one could be. Every card is asked with Direct3D
            // 11 before the first one with Direct3D 12)
            const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
            bool newGeforce = false;
            for (size_t i = 0; i < list.size(); ++i) {
                D3D_FEATURE_LEVEL has{};
                const bool said11 = SUCCEEDED(createDevice11(list[i], D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, nullptr, &has, nullptr));
                const bool has12 = said11 && has >= D3D_FEATURE_LEVEL_12_0;
                all = all && has12;
                if (nvidia[i] && said11) (has12 ? newGeforce : oldGeforce) = true;
            }
            oldGeforce = oldGeforce && !newGeforce;  // (with a newer one too, that one draws)
            for (IDXGIAdapter1* a : list) all = all && SUCCEEDED(createDevice(a, D3D_FEATURE_LEVEL_12_0, __uuidof(ID3D12Device), nullptr));
        }
        for (IDXGIAdapter1* a : list) a->Release();
        factory->Release();
        if (all) cards = now;
    }
    if (d3d12) FreeLibrary(d3d12);
    if (d3d11) FreeLibrary(d3d11);
    if (dxgi) FreeLibrary(dxgi);
    return all;
}

}  // namespace stardraft::render
