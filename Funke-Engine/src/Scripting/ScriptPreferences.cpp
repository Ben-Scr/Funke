#include "pch.hpp"
#include "Scripting/ScriptPreferences.hpp"
#include "Core/Platform.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/StreamText.hpp"

#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>

namespace Funke::ScriptPreferences {
    namespace {
        struct UnsupportedFormat {};
        struct Store {
            Json::Value Values = Json::Value::MakeObject();
            bool Dirty = false;
        };
        std::mutex s_Mutex;
        std::map<std::string, Store> s_Stores;

        Store& Open(const std::string& path) {
            if (auto it = s_Stores.find(path); it != s_Stores.end()) return it->second;
            const auto file = Path::FromUtf8(path);
            if (!std::filesystem::exists(file)) return s_Stores.try_emplace(path).first->second;

            // Publish a store only after a complete read or a successful recovery.
            std::ifstream input(file, std::ios::binary);
            if (!input) throw std::runtime_error("Cannot open player preferences");
            const auto contents = ReadStreamText(input);
            if (input.bad() || !input.eof()) throw std::runtime_error("Cannot read player preferences");
            input.close();
            Json::Value root;
            if (Json::TryParse(contents, root)) {
                // Files without a version predate the versioned format.
                if (const auto* version = root.FindMember("version"); version &&
                    (!version->IsNumber() || version->GetNumberKind() == Json::Value::NumberKind::Double || version->AsIntOr(0) != 1))
                    throw UnsupportedFormat{};
                if (auto* values = root.FindMember("values"); values && values->IsObject()) {
                    return s_Stores.emplace(path, Store{ std::move(*values) }).first->second;
                }
            }
            const auto backup = path + ".corrupt-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
            std::filesystem::rename(file, Path::FromUtf8(backup));
            FNK_CORE_WARN_TAG("PlayerPrefs", "Unreadable preferences moved to {}", backup);
            return s_Stores.try_emplace(path).first->second;
        }

        bool Flush(const std::string& path, Store& store) {
            if (!store.Dirty) return true;
            auto root = Json::Value::MakeObject();
            root.AddMember("version", 1);
            root.AddMember("values", store.Values);
            if (!File::WriteAllText(path, Json::Stringify(root, true))) return false;
            store.Dirty = false;
            return true;
        }
    }

    int Access(const char* path, int op, const char* key, int keyBytes, uint64_t* value, char* text, int capacity) noexcept {
        if (!path || keyBytes < 0 || capacity < 0 || (keyBytes && !key)) return -2;
        try {
            std::lock_guard lock(s_Mutex);
            static std::string s_LastPath, s_LastFilename;
            if (s_LastFilename.empty() || s_LastPath != path) {
                s_LastFilename = Path::ToUtf8(Path::FromUtf8(path).lexically_normal().make_preferred());
                s_LastPath = path;
            }
            const std::string& filename = s_LastFilename;
            if (op == Save && !s_Stores.contains(filename)) return 0;
            auto& store = Open(filename);
            if (op == Save) return Flush(filename, store) ? 0 : -2;
            if (op == DeleteAll) { store.Values = Json::Value::MakeObject(); store.Dirty = true; return 0; }
            if (!keyBytes) return -2;
            const std::string name(key, keyBytes);
            auto* entry = store.Values.FindMember(name);
            if (op == HasKey) return entry ? 1 : 0;
            if (op == DeleteKey) {
                if (entry) {
                    std::erase_if(store.Values.GetMembers(), [&](const auto& item) { return item.first == name; });
                    store.Dirty = true;
                }
                return 0;
            }
            if (!value || op < GetInt || op > SetString) return -2;
            static constexpr const char* kinds[] = {"int", "float", "string"};
            const char* kind = kinds[op % 3];
            if (op <= GetString) {
                const auto* saved = entry ? entry->FindMember(kind) : nullptr;
                if (!saved) return -1;
                if (op == GetString) {
                    if (!saved->IsString()) return -1;
                    const auto& str = saved->AsStringOr();
                    if (str.size() > INT_MAX) return -2;
                    if (text && capacity >= static_cast<int>(str.size())) std::memcpy(text, str.data(), str.size());
                    return static_cast<int>(str.size());
                }
                if (!saved->IsNumber()) return -1;
                *value = op == GetInt ? static_cast<uint64_t>(saved->AsInt64Or(0)) : std::bit_cast<uint64_t>(saved->AsDoubleOr(0.0));
                return 0;
            }
            if (op == SetString && capacity && !text) return -2;
            if (op == SetFloat && !std::isfinite(std::bit_cast<double>(*value))) return -2;
            auto typed = Json::Value::MakeObject();
            if (op == SetInt) typed.AddMember(kind, std::bit_cast<int64_t>(*value));
            if (op == SetFloat) typed.AddMember(kind, std::bit_cast<double>(*value));
            if (op == SetString) typed.AddMember(kind, std::string(text ? text : "", capacity));
            store.Values.AddMember(name, std::move(typed));
            store.Dirty = true;
            return 0;
        } catch (const UnsupportedFormat&) { return UnsupportedVersion; }
        catch (...) { return -2; }
    }

    void SavePending() noexcept {
        try {
            std::lock_guard lock(s_Mutex);
            for (auto& [path, store] : s_Stores)
                if (!Flush(path, store)) FNK_CORE_ERROR_TAG("PlayerPrefs", "Could not save {}", path);
        } catch (...) { FNK_CORE_ERROR_TAG("PlayerPrefs", "Could not save pending preferences"); }
    }

    namespace {
        // The application name, company and prefs profile come from the same bindings scripts read them through.
        const NativeBindings& Bindings() {
            static const NativeBindings bindings = [] {
                NativeBindings table{};
                ScriptBindings::PopulateNativeBindings(table);
                return table;
            }();
            return bindings;
        }
    }

    std::string DataPathSegment(std::string value, const char* fallback) {
			const auto first = value.find_first_not_of(" \t\r\n");
			if (first == value.npos) return fallback;
			value = value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
			for (char& c : value) {
				if (c == '/' || c == '\\'
#ifdef FNK_PLATFORM_WINDOWS
					|| static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"|?*").find(c) != std::string_view::npos
#endif
				) c = '_';
			}
			value.erase(value.find_last_not_of(". ") + 1);
			return value.empty() ? fallback : value;
		}


    std::filesystem::path GameDataDirectory(bool temporary) {
            const auto root = temporary ? std::filesystem::temp_directory_path() : Platform::GetUserDataRoot();
            if (root.empty()) return {};
            const NativeBindings& api = Bindings();
            auto read = [](auto get) -> std::string {
                if (!get) return {};
                const int bytes = get(nullptr, 0);
                if (bytes <= 0) return {};
                std::string text(static_cast<size_t>(bytes) + 1, '\0');
                get(text.data(), static_cast<int>(text.size()));
                text.resize(std::strlen(text.c_str()));
                return text;
            };
            auto directory = root / Path::FromUtf8(DataPathSegment(read(api.Application_GetCompanyBuffer), "DefaultCompany"))
                / Path::FromUtf8(DataPathSegment(read(api.Application_GetNameBuffer), "UntitledGame"));
            const auto profile = temporary ? std::string{} : read(api.Application_GetPrefsProfileBuffer);
            if (!profile.empty())
                directory = directory / "Profiles" / Path::FromUtf8(DataPathSegment(profile, "Test"));
            return directory;
        }

    std::string GetSavedLanguage() {
        try {
            const auto directory = GameDataDirectory(false);
            if (directory.empty()) return {};
            const auto path = Path::ToUtf8(directory / "prefs.json");
            constexpr char key[] = "Funke.Language";
            uint64_t unused = 0;
            const int bytes = ScriptPreferences::Access(path.c_str(), ScriptPreferences::GetString, key, sizeof(key)-1, &unused, nullptr, 0);
            if (bytes <= 0) return {};
            std::string language(static_cast<size_t>(bytes), '\0');
            if (ScriptPreferences::Access(path.c_str(), ScriptPreferences::GetString, key, sizeof(key)-1, &unused, language.data(), bytes) != bytes) return {};
            return language;
        } catch (...) { return {}; }
    }
}
