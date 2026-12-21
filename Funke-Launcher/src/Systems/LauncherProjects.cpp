#include "Systems/LauncherController.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Platform.hpp"
#include "Utils/LocalTime.hpp"
#include "Utils/StringHelper.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <limits>
#include <sstream>

namespace Funke {
	static void AddSaturating(std::uintmax_t& total, std::uintmax_t value) {
		const std::uintmax_t maxValue = std::numeric_limits<std::uintmax_t>::max();
		total = value > maxValue - total ? maxValue : total + value;
	}

	static std::uintmax_t CalculateProjectDirectorySize(const std::filesystem::path& root, std::string& errorMessage, const OwnedTask::StopToken& stop) {
		std::error_code ec;
		if (!std::filesystem::exists(root, ec) || ec) {
			errorMessage = ec ? ec.message() : "Project folder not found.";
			return 0;
		}

		if (!std::filesystem::is_directory(root, ec) || ec) {
			errorMessage = ec ? ec.message() : "Project path is not a folder.";
			return 0;
		}

		std::uintmax_t total = 0;
		std::vector<std::filesystem::path> pendingDirectories;
		pendingDirectories.push_back(root);

		while (!pendingDirectories.empty() && !stop.stop_requested()) {
			std::filesystem::path current = std::move(pendingDirectories.back());
			pendingDirectories.pop_back();

			ec.clear();
			std::filesystem::directory_iterator it(
				current,
				std::filesystem::directory_options::skip_permission_denied,
				ec);
			if (ec) {
				if (current == root) {
					errorMessage = ec.message();
					return 0;
				}
				continue;
			}

			const std::filesystem::directory_iterator end;
			while (it != end && !stop.stop_requested()) {
				const std::filesystem::directory_entry& entry = *it;

				std::error_code entryError;
				if (entry.is_symlink(entryError) && !entryError) {
					// Avoid counting linked directories outside the project or following cycles.
				}
				else {
					entryError.clear();
					if (entry.is_directory(entryError) && !entryError) {
						pendingDirectories.push_back(entry.path());
					}
					else {
						entryError.clear();
						if (entry.is_regular_file(entryError) && !entryError) {
							entryError.clear();
							const std::uintmax_t fileSize = entry.file_size(entryError);
							if (!entryError) {
								AddSaturating(total, fileSize);
							}
						}
					}
				}

				ec.clear();
				it.increment(ec);
				if (ec) {
					break;
				}
			}
		}

		return total;
	}

	// Unix seconds the project folder was created; 0 when it can't be read.
	std::int64_t LauncherController::ProjectCreatedAtUnix(const std::string& projectPath) {
#ifdef FNK_PLATFORM_WINDOWS
		WIN32_FILE_ATTRIBUTE_DATA data{};
		if (!GetFileAttributesExW(Path::FromUtf8(projectPath).c_str(), GetFileExInfoStandard, &data)) return 0;
		ULARGE_INTEGER ticks{};
		ticks.LowPart = data.ftCreationTime.dwLowDateTime;
		ticks.HighPart = data.ftCreationTime.dwHighDateTime;
		// FILETIME counts 100 ns steps from 1601; shift to the Unix epoch.
		constexpr std::uint64_t k_UnixEpochTicks = 116444736000000000ULL;
		return ticks.QuadPart > k_UnixEpochTicks ? static_cast<std::int64_t>((ticks.QuadPart - k_UnixEpochTicks) / 10000000ULL) : 0;
#else
		// No portable birth time; the folder's modification time is the closest stand-in.
		std::error_code ec;
		const auto fileTime = std::filesystem::last_write_time(Path::FromUtf8(projectPath), ec);
		if (ec) return 0;
		return std::chrono::duration_cast<std::chrono::seconds>(
			std::chrono::file_clock::to_sys(fileTime).time_since_epoch()).count();
#endif
	}

	const LauncherController::ProjectCard& LauncherController::GetProjectCard(const LauncherProjectEntry& entry) {
		if (m_CardRevision != m_Registry.GetRevision()) {
			m_ProjectCards.clear();
			m_CardRevision = m_Registry.GetRevision();
		}
		auto [it, inserted] = m_ProjectCards.try_emplace(entry.Path);
		auto& card = it->second;
		if (inserted) {
			card.ThumbnailPath = Path::Combine(entry.Path, ".funke", "thumbnail.png");
			card.LastOpened = ParseProjectTime(entry.LastOpened);
		}
		if (!card.LastOpened) return card;
		const auto now = std::time(nullptr);
		if (card.UpdatedAt != now) {
			card.RelativeTime = FormatRelativeTime(*card.LastOpened, now);
			card.UpdatedAt = now;
		}
		return card;
	}

	std::shared_ptr<LauncherController::ProjectSizeTaskState> LauncherController::GetOrStartProjectSizeTask(const LauncherProjectEntry& entry) {
		auto existing = m_ProjectSizeTasks.find(entry.Path);
		if (existing != m_ProjectSizeTasks.end()) {
			return existing->second;
		}

		auto slot = std::find_if(m_ActiveSizeScans.begin(), m_ActiveSizeScans.end(), [](const auto& weak) {
			auto active = weak.lock();
			return !active || active->Finished.load(std::memory_order_acquire);
		});
		if (slot == m_ActiveSizeScans.end()) return {};

		auto task = std::make_shared<ProjectSizeTaskState>();
		task->Worker.Start([state = task.get(), path = entry.Path](OwnedTask::StopToken stop) {
			struct Publish {
				ProjectSizeTaskState* State;
				~Publish() { State->Finished.store(true, std::memory_order_release); }
			} publish{state};
			std::string error;
			const auto bytes = CalculateProjectDirectorySize(Path::FromUtf8(path), error, stop);
			if (stop.stop_requested() || !error.empty()) return;
			const std::uintmax_t maxSize = std::numeric_limits<std::size_t>::max();
			state->DisplayText = StringHelper::ToIEC(static_cast<std::size_t>(std::min(bytes, maxSize)));
		});
		*slot = task;
		m_ProjectSizeTasks.emplace(entry.Path, task);
		return task;
	}

	std::string LauncherController::GetProjectSizeDisplayText(const LauncherProjectEntry& entry) {
		const auto task = GetOrStartProjectSizeTask(entry);
		if (!task || !task->Finished.load(std::memory_order_acquire)) return "calculating...";
		return task->DisplayText;
	}

	void LauncherController::RequestProjectDelete(const LauncherProjectEntry& entry) {
		m_PendingDeleteProject = entry;
		m_DeleteError.clear();
		m_OpenDeleteConfirmPopup = true;
		m_OpenDeleteFinalConfirmPopup = false;
	}

	void LauncherController::RequestProjectRename(const LauncherProjectEntry& entry) {
		m_PendingRenameProject = entry;
		// Pre-fill the editable buffer with the current name so a user who
		// just wants to tweak the casing or fix a typo doesn't have to retype.
		std::snprintf(m_RenameBuffer, sizeof(m_RenameBuffer), "%s", entry.Name.c_str());
		m_OpenRenamePopup = true;
	}

	void LauncherController::RemoveProjectFromList(const LauncherProjectEntry& entry) {
		// Copy path before mutating: entry may reference a string inside m_Registry's vector (invalidated by remove_if).
		const std::string path = entry.Path;
		m_Registry.RemoveProject(path);
		m_Registry.Save();
		m_ProjectSizeTasks.erase(path);
		m_CreatedAtCache.erase(path);
		m_EngineVersionCache.erase(path);
		if (m_SelectedProjectPath == path) {
			m_SelectedProjectPath.clear();
		}
	}

	const LauncherProjectEntry* LauncherController::GetSelectedProject() const {
		if (m_SelectedProjectPath.empty()) return nullptr;
		for (const auto& entry : m_Registry.GetProjects()) {
			if (entry.Path == m_SelectedProjectPath) return &entry;
		}
		return nullptr;
	}

	void LauncherController::OpenProjectInExplorer(const LauncherProjectEntry& entry) {
		std::error_code ec;
		if (!std::filesystem::exists(entry.Path, ec) || ec) {
			ShowError(ec ? "Project folder could not be checked: " + ec.message() : "Project folder not found");
			return;
		}

		if (!Platform::OpenPath(Path::FromUtf8(entry.Path))) {
			ShowError("Failed to open project in the file manager");
		}
	}

	void LauncherController::BrowseForExistingProject() {
		const std::string path = PickFolder("Select Funke Project Folder");
		if (path.empty()) return;
		if (!FunkeProject::Validate(path)) {
			ShowError("Not a valid Funke project (missing project.json or Assets/)");
			return;
		}
		FunkeProject project;
		std::string loadError;
		if (FunkeProject::TryLoad(path, project, &loadError, false)) {
			m_Registry.AddProject(project.Name, project.RootDirectory);
			m_Registry.Save();
		}
		else {
			ShowError(loadError);
		}
	}

	const LauncherProjectView::Entries& LauncherController::GetSortedProjectsView() {
		const uint64_t revision = m_Registry.GetRevision();
		if (m_CreationDates.valid() && m_CreationDates.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
			auto dates = m_CreationDates.get();
			if (m_CreationDatesRevision == revision) {
				m_CreatedAtCache.merge(dates);
				m_ProjectView = {};
			}
		}
		if (m_Settings.Sort == LauncherSettings::SortMode::CreatedAt && !m_CreationDates.valid()
			&& m_CreationDatesRevision != revision) {
			// Pass owned paths, never pointers into a registry that can be replaced during the scan.
			CreationDates missing;
			for (const auto& entry : m_Registry.GetProjects()) {
				if (!m_CreatedAtCache.contains(entry.Path)) missing.try_emplace(entry.Path, 0);
			}
			m_CreationDatesRevision = revision;
			if (!missing.empty()) {
				m_CreationDates = std::async(std::launch::async, [dates = std::move(missing)]() mutable {
					for (auto& [path, timestamp] : dates) timestamp = ProjectCreatedAtUnix(path);
					return std::move(dates);
				});
			}
		}
		return m_ProjectView.Sorted(m_Registry, m_Settings, [&](const LauncherProjectEntry* entry) -> std::int64_t {
			const auto found = m_CreatedAtCache.find(entry->Path);
			return found == m_CreatedAtCache.end() ? 0 : found->second;
		});
	}

	void LauncherController::RefreshProjectsList() {
		StartProjectValidation();
	}

	std::string LauncherController::FormatLocalDateTime(std::int64_t secondsSinceEpoch) {
		if (secondsSinceEpoch <= 0) return "unknown";
		std::time_t t = static_cast<std::time_t>(secondsSinceEpoch);
		std::tm tm{};
		if (!LocalTime::TryConvert(t, tm)) return "unknown";
		std::ostringstream ss;
		ss << std::put_time(&tm, "%Y-%m-%d %H:%M");
		return ss.str();
	}

	std::string LauncherController::PickFolder(const std::string& title) {
		const std::optional<std::filesystem::path> picked = Platform::PickFolder({}, title);
		return picked ? Path::ToUtf8(*picked) : std::string();
	}

}

namespace Funke::LauncherUI {
	// "DungeonSwiper" -> "DS", "Test Game" -> "TG", "Test54" -> "T5".
	std::string ProjectInitials(std::string_view name) {
		std::string out;
		auto pushChar = [&](size_t i) -> size_t {
			const unsigned char c = static_cast<unsigned char>(name[i]);
			size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 4;
			len = std::min(len, name.size() - i);
			if (len == 1) out += static_cast<char>(std::toupper(c));
			else out.append(name.substr(i, len));
			return len;
		};

		size_t i = 0;
		while (i < name.size() && static_cast<unsigned char>(name[i]) < 0x80
			&& !std::isalnum(static_cast<unsigned char>(name[i]))) {
			++i;
		}
		if (i >= name.size()) return "?";

		const size_t firstLen = pushChar(i);
		for (size_t j = i + firstLen; j < name.size(); ++j) {
			const unsigned char c = static_cast<unsigned char>(name[j]);
			const unsigned char prev = static_cast<unsigned char>(name[j - 1]);
			if (c >= 0x80 || prev >= 0x80) continue;
			const bool wordStart = !std::isalnum(prev) && std::isalnum(c);
			const bool camel = std::isupper(c) != 0;
			const bool digitRun = std::isdigit(c) && !std::isdigit(prev);
			if (wordStart || camel || digitRun) {
				pushChar(j);
				break;
			}
		}
		return out;
	}
}
