#pragma once
#include "Profiles.h"
#include <functional>
namespace nuka {
bool TuningSmokeTest(const std::filesystem::path& root);
void TuningTarget(std::string_view mesh);
bool TuningVisible();
void StartTuning(const std::filesystem::path& root,std::function<void(DrinkMap)> publish,std::function<bool(bool)> previewSession);
}
