#include "PCH.h"
#include "Tuning.h"
#include "ReleaseVersion.h"

#include <delayimp.h>
#include <fusionframework/Require.h>
#include <fusionui/FusionUI.h>

#include <atomic>

namespace {
using fusionframework::require::kFramework;

FARPROC WINAPI UseF4SELoadedFramework(unsigned notification, PDelayLoadInfo info) {
    if (notification != dliNotePreLoadLibrary || _stricmp(info->szDll, kFramework.file) != 0)
        return nullptr;
    return reinterpret_cast<FARPROC>(GetModuleHandleA(kFramework.file));
}

int DelayLoadFailure(DWORD code) {
    if (code == VcppException(ERROR_SEVERITY_ERROR, ERROR_MOD_NOT_FOUND)
        || code == VcppException(ERROR_SEVERITY_ERROR, ERROR_PROC_NOT_FOUND))
        return EXCEPTION_EXECUTE_HANDLER;
    return EXCEPTION_CONTINUE_SEARCH;
}

bool ResolveFrameworkImports() {
    // Resolve the entire UI API before any client callback or worker can call it.
    __try {
        return SUCCEEDED(__HrLoadAllImportsForDll(kFramework.file));
    } __except (DelayLoadFailure(GetExceptionCode())) {
        return false;
    }
}
}

extern "C" const PfnDliHook __pfnDliNotifyHook2 = UseF4SELoadedFramework;

namespace nuka {
namespace {
class Editor final : public fusionui::Client {
    void Draw(const fusionui::FrameContext&) override { DrawTuningEditor(); }
    void OnFocusChanged(bool focused) override { TuningFocusChanged(focused); }
} editor;

class Overlay final : public fusionui::Client {
    void Draw(const fusionui::FrameContext&) override { DrawTuningOverlay(); }
} overlayClient;

std::atomic_bool editorRegistered = false;
bool overlayRegistered = false;
}

void ConnectTuningUI(REL::Version runtime) {
    if (runtime != F4SE::RUNTIME_1_10_163 && runtime != F4SE::RUNTIME_1_11_240) {
        REX::INFO("Fusion Framework has no settings support on runtime {}; DBL uses its saved files.", runtime.string());
        return;
    }

    // F4SE initializes the host. Loading the DLL ourselves would bypass its runtime checks.
    const auto module = GetModuleHandleA(kFramework.file);
    if (!module || !F4SE::GetPluginInfo("FusionFramework")) {
        REX::WARN("DBL in-game settings require Fusion Framework 1.0.0 or later in the 1.x series (Nexus mod 111399).");
        return;
    }
    const auto version = reinterpret_cast<std::uint32_t (*)()>(GetProcAddress(module, kFramework.versionExport));
    const std::uint32_t installed = version ? version() : 0;
    if ((installed >> 20) != (kFramework.version >> 20) || installed < kFramework.version
        || !ResolveFrameworkImports()) {
        REX::WARN("The loaded Fusion Framework does not provide DBL's settings API. Install the published framework (Nexus mod 111399).");
        return;
    }

    if (!fusionui::Register(editor, {
            .name = "DBL Appearance",
            .pausesGame = true,
            .settings = true,
            .settingsLabel = "Dynamic Bottle Liquids",
            .settingsVersion = nuka::releaseVersion,
            .capturesCharacters = true,
        })) {
        REX::WARN("Fusion Framework could not register the DBL settings page.");
        return;
    }
    overlayRegistered = fusionui::Register(overlayClient, {
        .name = "DBL Performance",
        .modal = false,
        .padPointer = false,
    });
    editorRegistered.store(true);
    REX::INFO("DBL registered in Fusion Framework {}.{}.{} Mod Settings. Performance overlay registered: {}.",
        installed >> 20, (installed >> 10) & 0x3FF, installed & 0x3FF, overlayRegistered);
}

bool TuningUIRegistered() { return editorRegistered.load(); }

void CloseTuningEditor() {
    if (TuningUIRegistered() && TuningVisible()) fusionui::Close(editor);
}

void TickTuningUI() {
    if (!TuningUIRegistered() || !fusionui::Available()) return;

    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    const bool focused = foregroundProcess == GetCurrentProcessId();
    static bool wasFocused = false;
    const auto action = PollTuningHotkeys(focused);
    if (action == TuningHotkeyAction::CloseEditor || (wasFocused && !focused)) CloseTuningEditor();
    else if (action == TuningHotkeyAction::OpenEditor) fusionui::Open(editor);
    wasFocused = focused;

    if (!overlayRegistered) return;
    static bool overlayOpen = false;
    const bool showOverlay = focused && TuningOverlayRequested() && !TuningVisible();
    if (showOverlay && !overlayOpen) overlayOpen = fusionui::Open(overlayClient);
    if (!showOverlay && overlayOpen) {
        fusionui::Close(overlayClient);
        overlayOpen = false;
    }
}
}
