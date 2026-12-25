#pragma once

#include "shared.hpp"

namespace TigleSound {

struct AppConfig {
    SoundParams params;
    int preset;
    int startMinimized;
};

void GetIniPath(wchar_t* outPath, size_t cap);
void LoadConfig(AppConfig* cfg);
void SaveConfig(const AppConfig* cfg);
void ApplyPreset(AppConfig* cfg, int preset);
void PublishParams(SoundParams* p);

bool IsRunAtStartup();
void SetRunAtStartup(bool enable);

} // namespace TigleSound
