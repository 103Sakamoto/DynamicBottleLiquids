#pragma once
#include "Profiles.h"
#include <REL/Version.h>
#include <functional>

namespace nuka {
enum class TuningHotkeyAction { None, OpenEditor, CloseEditor };

void TuningTarget(const DrinkProfile&,const std::shared_ptr<DrinkMap>&);
void ResetTuningTarget();
void StartTuning(const std::filesystem::path& root, std::function<void(DrinkMap)> publish);

bool TuningVisible();
void TuningFocusChanged(bool focused);
TuningHotkeyAction PollTuningHotkeys(bool focused);
bool TuningOverlayRequested();
void DrawTuningEditor();
void DrawTuningOverlay();

void ConnectTuningUI(REL::Version runtime);
bool TuningUIRegistered();
void CloseTuningEditor();
void TickTuningUI();
}

