#pragma once

#include <windows.h>

namespace TigleSound {

bool IsApoRegistered();
bool InstallApo(wchar_t* outMsg, size_t cap);
bool UninstallApo(wchar_t* outMsg, size_t cap);

} // namespace TigleSound
