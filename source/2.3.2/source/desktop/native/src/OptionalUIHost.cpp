#include "PCH.h"
#include "Tuning.h"
#include <atomic>

#if defined(DBL_UI_MF)
namespace RE { class InputEvent; }
#include "F4SEMenuFramework.h"
#elif defined(DBL_UI_DMUI)
#include <DearModdingUI/Client.h>
#endif

namespace nuka {
#if defined(DBL_UI_MF) || defined(DBL_UI_DMUI)
namespace {
std::atomic_bool ready = false;

#if defined(DBL_UI_MF)
MENU_WINDOW overlayWindow = nullptr;

void __stdcall DrawEditor() { DrawTuningEditor(); }

void __stdcall DrawOverlay() {
    using namespace ImGuiMCP;
    SetNextWindowPos({16, 16}, ImGuiCond_Always, {0, 0});
    SetNextWindowBgAlpha(.8f);
    if (Begin("DBL Performance##DBLOverlay", nullptr, ImGuiWindowFlags_NoInputs
            | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing
            | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings)) {
        DrawTuningOverlay();
    }
    End();
}
#else
dmui::Client client{"DynamicBottleLiquids", "Dynamic Bottle Liquids", dmui::Version{2, 3}, "sliders"};
DMUI_PageHandle overlayPage{};
#endif
}
#endif

void ConnectTuningUI(REL::Version) {
#if defined(DBL_UI_MF)
    const auto module = F4SEMenuFramework_GetHostModule();
    if (!module) {
        REX::WARN("F4SE Menu Framework is unavailable. DBL uses saved settings.");
        return;
    }
    // The SDK calls cimgui exports without a null check. Validate the used API before registering.
    for (const auto* name : {
#include "MfRequiredExports.inc"
    }) {
        if (!GetProcAddress(module, name)) {
            REX::WARN("F4SE Menu Framework is missing {}. DBL uses saved settings.", name);
            return;
        }
    }
    const auto add = reinterpret_cast<F4SEMenuFramework::Model::AddWindowFunction>(GetProcAddress(module, "AddWindow"));
    const auto section = reinterpret_cast<F4SEMenuFramework::Model::AddSectionItemFunction>(GetProcAddress(module, "AddSectionItem"));
    section("Dynamic Bottle Liquids/Settings", DrawEditor);
    overlayWindow = add(DrawOverlay);
    if (overlayWindow) overlayWindow->BlockUserInput = false;
    ready = true;
    REX::INFO("DBL registered in F4SE Menu Framework. Performance overlay registered: {}.", overlayWindow != nullptr);
#elif defined(DBL_UI_DMUI)
    if (!client.Connect()) {
        REX::WARN("Dear Modding UI is unavailable or has an incompatible API. DBL uses saved settings.");
        return;
    }
    const auto editor = client.AddPage({
        .id = "appearance", .displayName = "DBL Appearance", .kind = DMUI_PAGE_KIND_SETTINGS
    }, [] { DrawTuningEditor(); });
    if (!editor) {
        REX::WARN("Dear Modding UI could not register the DBL settings page.");
        return;
    }
    const auto overlay = client.AddPage({
        .id = "performance", .displayName = "DBL Performance", .kind = DMUI_PAGE_KIND_OVERLAY
    }, [] { DrawTuningOverlay(); });
    if (overlay) {
        DMUI_ManagedOverlayOptions options{};
        options.anchor = DMUI_OVERLAY_ANCHOR_TOP_LEFT;
        options.offset = {16, 16};
        options.size = {460, 230};
        options.minimumSize = {440, 210};
        options.maximumSize = {4096, 4096};
        options.opacity = options.contentScale = 1;
        options.backgroundVisible = options.borderVisible = 1;
        if (client.ConfigureOverlay(*overlay, options)) overlayPage = *overlay;
    }
    ready = true;
    REX::INFO("DBL registered in Dear Modding UI. Performance overlay registered: {}.", overlayPage != 0);
#else
    REX::INFO("DBL in-game UI disabled by installer choice. Saved settings remain active.");
#endif
}

bool TuningUIRegistered() {
#if defined(DBL_UI_MF) || defined(DBL_UI_DMUI)
    return ready.load();
#else
    return false;
#endif
}

// The external framework owns its settings screen.
void CloseTuningEditor() {}

void TickTuningUI() {
#if defined(DBL_UI_MF) || defined(DBL_UI_DMUI)
    if (!TuningUIRegistered()) return;
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    const bool focused = foregroundProcess == GetCurrentProcessId();
    PollTuningHotkeys(focused);
    const bool show = focused && TuningOverlayRequested();
#if defined(DBL_UI_MF)
    if (overlayWindow) overlayWindow->IsOpen = show;
#else
    if (!overlayPage) return;
    static bool showing = false;
    if (show == showing) return;
    if (show ? client.RequestFrame(overlayPage) : client.ReleaseFrame(overlayPage)) showing = show;
#endif
#endif
}
}
