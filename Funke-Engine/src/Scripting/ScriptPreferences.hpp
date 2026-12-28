#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace Funke::ScriptPreferences {
    inline constexpr int UnsupportedVersion = -3;
    enum Operation { GetInt, GetFloat, GetString, SetInt, SetFloat, SetString, HasKey, DeleteKey, DeleteAll, Save };
    int Access(const char* path, int operation, const char* key, int keyBytes, uint64_t* value, char* text, int capacity) noexcept;
    void SavePending() noexcept;

    // A company, game or profile name as one safe folder name; `fallback` when nothing usable is left.
    std::string DataPathSegment(std::string value, const char* fallback);
    // <user data>/<company>/<game>[/Profiles/<profile>], or the temp folder variant. Empty without a user data root.
    std::filesystem::path GameDataDirectory(bool temporary);
    // "Funke.Language" from the game's prefs.json, read natively so it works before or without a script runtime.
    std::string GetSavedLanguage();
}

