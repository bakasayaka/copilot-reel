#pragma once
#include "app_types.h"

namespace reel {
std::wstring ConfigPath();
std::vector<AppTarget> LoadTargets(std::wstring& error);
// Replaces apps.ini. When the last LoadTargets could not read it, the file is kept first as
// apps.ini.unreadable.<time>.bak, and nothing is saved while that copy fails.
bool SaveTargets(const std::vector<AppTarget>& targets, std::wstring& error);
// Apps taken out of the reel keep their settings in parked.ini beside apps.ini, most recent
// first. A missing file is an empty list; a damaged one is left in place, ignored and reported,
// and SaveParked keeps a copy of it as SaveTargets does.
std::wstring ParkedPath();
std::vector<AppTarget> LoadParked(std::wstring& error);
bool SaveParked(const std::vector<AppTarget>& parked, std::wstring& error);
// What a message box says when a small setting (preferences.ini, behavior.ini) could not be written.
std::wstring SettingNotSaved();
}
