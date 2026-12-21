#include "Systems/LauncherController.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Platform.hpp"
#include "Utils/CaseInsensitiveSearch.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <unordered_set>

namespace Funke {
	void LauncherController::RefreshProjectTemplates() {
		if (m_TemplateDiscovery.valid()) {
			// A template can change while its previous manifest is being read.
			m_TemplateDiscoveryQueued = true;
			return;
		}
		try {
			m_TemplateDiscovery = std::async(std::launch::async, &ProjectTemplates::Discover);
		}
		catch (const std::exception& error) {
			ShowError(error.what());
		}
	}

	void LauncherController::PollProjectTemplates(bool wait) {
		if (!m_TemplateDiscovery.valid()) return;
		if (!wait && m_TemplateDiscovery.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
		if (m_TemplateDiscoveryQueued) {
			m_TemplateDiscovery.wait();
			m_TemplateDiscovery = {};
			m_TemplateDiscoveryQueued = false;
			RefreshProjectTemplates();
			if (wait) PollProjectTemplates(true);
			return;
		}

		// Publish only between frames. Both tile views hold pointers into the catalog.
		try {
			auto discovered = m_TemplateDiscovery.get();
			m_TemplateFilter.reset();
			m_ProjectTemplates = std::move(discovered);
		}
		catch (const std::exception& error) {
			ShowError(error.what());
			return;
		}
		m_TemplateCategories.clear();
		m_CustomTemplateCount = 0;
		std::unordered_set<std::string_view> categories;
		for (const auto& item : m_ProjectTemplates) {
			if (item.IsUserTemplate) ++m_CustomTemplateCount;
			if (!item.Category.empty() && categories.insert(item.Category).second)
				m_TemplateCategories.push_back(item.Category);
		}
		if (!categories.contains(m_TemplateCategoryFilter)) m_TemplateCategoryFilter.clear();
		if (!categories.contains(m_TemplatePageCategory)) m_TemplatePageCategory.clear();
		if (!GetSelectedTemplate()) {
			m_SelectedTemplateId.clear();
			for (const ProjectTemplate& projectTemplate : m_ProjectTemplates) {
				if (projectTemplate.Id == ProjectTemplates::k_DefaultTemplateId) {
					m_SelectedTemplateId = projectTemplate.Id;
				}
			}
			if (m_SelectedTemplateId.empty() && !m_ProjectTemplates.empty()) {
				m_SelectedTemplateId = m_ProjectTemplates.front().Id;
			}
		}
	}

	void LauncherController::FilterTemplatePage() {
		FilterProjectTemplates(m_TemplatePageCategory, m_TemplatePageSearch);
		const auto& customTemplates = m_TemplateFilter->Custom;
		const auto& builtInTemplates = m_TemplateFilter->BuiltIn;

		const auto isPageSelection = [&](const ProjectTemplate* item) { return item->Id == m_TemplatePageSelectedId; };
		if (std::none_of(builtInTemplates.begin(), builtInTemplates.end(), isPageSelection)
			&& std::none_of(customTemplates.begin(), customTemplates.end(), isPageSelection)) {
			const auto& firstGroup = builtInTemplates.empty() ? customTemplates : builtInTemplates;
			m_TemplatePageSelectedId = firstGroup.empty() ? std::string{} : firstGroup.front()->Id;
		}
	}

	void LauncherController::FilterProjectTemplates(const std::string& category, const std::string& query) {
		if (m_TemplateFilter && m_TemplateFilter->Category == category && m_TemplateFilter->Query == query) return;
		auto& result = m_TemplateFilter.emplace();
		result.Category = category;
		result.Query = query;
		const CaseInsensitiveSearch search(query);
		for (const auto& item : m_ProjectTemplates) {
			if (!category.empty() && item.Category != category) continue;
			if (!search.Contains(item.DisplayName) && !search.Contains(item.Description)) continue;
			result.All.push_back(&item);
			(item.IsUserTemplate ? result.Custom : result.BuiltIn).push_back(&item);
		}
	}

	const ProjectTemplate* LauncherController::GetSelectedTemplate() const {
		for (const ProjectTemplate& projectTemplate : m_ProjectTemplates) {
			if (projectTemplate.Id == m_SelectedTemplateId) {
				return &projectTemplate;
			}
		}
		return nullptr;
	}

	void LauncherController::OpenUserTemplatesFolder() {
		const std::string directory = ProjectTemplates::GetUserTemplatesDirectory();
		std::error_code ec;
		if (directory.empty() || (!std::filesystem::create_directories(Path::FromUtf8(directory), ec) && ec)
			|| !Platform::OpenPath(Path::FromUtf8(directory))) {
			m_CreateError = "Failed to open the template folder: " + directory;
		}
	}

	void LauncherController::RequestSaveAsTemplate(const LauncherProjectEntry& entry) {
		if (m_IsSavingTemplate) return;
		m_PendingTemplateProject = entry;
		m_SaveTemplateError.clear();
		m_SavedTemplate.reset();
		std::snprintf(m_TemplateNameBuffer, sizeof(m_TemplateNameBuffer), "%s", entry.Name.c_str());
		m_TemplateDescriptionBuffer[0] = '\0';
		FunkeProject project;
		const bool threeD = FunkeProject::TryLoad(entry.Path, project, nullptr, false) && project.PrefersThreeD();
		std::snprintf(m_TemplateCategoryBuffer, sizeof(m_TemplateCategoryBuffer), "%s", threeD ? "3D" : "2D");
		m_OpenSaveTemplatePopup = true;
	}

	void LauncherController::PollSaveTemplateTask() {
		std::optional<ProjectTemplate> result;
		std::string error;
		if (!PollTemplateTask(m_SaveTemplateTask, result, error)) return;

		m_IsSavingTemplate = false;
		if (result.has_value()) {
			m_SavedTemplate = std::move(result);
			RefreshProjectTemplates();
		}
		else {
			m_SaveTemplateError = error.empty() ? std::string("Saving the template failed.") : error;
		}
	}

	void LauncherController::StartTemplateTask(TemplateTaskState& task, TemplateTaskWork work) {
		ResetTemplateTask(task);
		{
			std::scoped_lock lock(task.Mutex);
			task.Stage = "Preparing...";
			task.Progress = 0.02f;
			task.Running = true;
		}

		task.Worker = std::thread([&task, work = std::move(work)]() {
			auto updateProgress = [&task](float progress, std::string_view stage) {
				std::scoped_lock lock(task.Mutex);
				task.Progress = progress;
				task.Stage = std::string(stage);
			};

			ProjectTemplate result;
			std::string error;
			bool success = false;
			try {
				success = work(result, error, updateProgress);
			}
			catch (const std::exception& e) {
				error = e.what();
			}

			std::scoped_lock lock(task.Mutex);
			if (success) task.Result = std::move(result);
			task.Error = std::move(error);
			task.Finished = true;
			task.Running = false;
			task.Success = success;
		});
	}

	bool LauncherController::PollTemplateTask(TemplateTaskState& task, std::optional<ProjectTemplate>& outResult, std::string& outError) {
		{
			std::scoped_lock lock(task.Mutex);
			if (!task.Finished) return false;
			if (task.Success) outResult = task.Result;
			outError = task.Error;
		}
		if (task.Worker.joinable()) {
			task.Worker.join();
		}
		ResetTemplateTask(task, false);
		return true;
	}

	void LauncherController::ResetTemplateTask(TemplateTaskState& task, bool clearWorker) {
		if (clearWorker && task.Worker.joinable()) {
			task.Worker.join();
		}

		std::scoped_lock lock(task.Mutex);
		task.Worker = std::thread();
		task.Result.reset();
		task.Error.clear();
		task.Stage = "Idle";
		task.Progress = 0.0f;
		task.Running = false;
		task.Finished = false;
		task.Success = false;
	}

	void LauncherController::BeginCreateProjectFromTemplate(const std::string& templateId) {
		m_SelectedTemplateId = templateId;
		m_TemplateCategoryFilter.clear();
		BeginCreateProject();
	}

	void LauncherController::OpenTemplateSourceProject(const ProjectTemplate& projectTemplate) {
		FunkeProject project;
		std::string error;
		if (!FunkeProject::TryLoad(projectTemplate.SourceProjectPath, project, &error, false)) {
			ShowError(error);
			return;
		}
		m_Registry.AddProject(project.Name, project.RootDirectory);
		m_Registry.Save();
		RefreshProjectsList();
		OpenProject(LauncherProjectEntry{ project.Name, project.RootDirectory });
	}

	void LauncherController::RequestEditTemplate(const ProjectTemplate& projectTemplate) {
		m_PendingEditTemplate = projectTemplate;
		m_EditTemplateError.clear();
		std::snprintf(m_EditTemplateNameBuffer, sizeof(m_EditTemplateNameBuffer), "%s", projectTemplate.DisplayName.c_str());
		std::snprintf(m_EditTemplateDescriptionBuffer, sizeof(m_EditTemplateDescriptionBuffer), "%s", projectTemplate.Description.c_str());
		std::snprintf(m_EditTemplateCategoryBuffer, sizeof(m_EditTemplateCategoryBuffer), "%s", projectTemplate.Category.c_str());
		std::snprintf(m_EditTemplateSourceBuffer, sizeof(m_EditTemplateSourceBuffer), "%s", projectTemplate.SourceProjectPath.c_str());
		m_OpenEditTemplatePopup = true;
	}

	void LauncherController::PollRefreshTemplateTask() {
		std::optional<ProjectTemplate> result;
		std::string error;
		if (!PollTemplateTask(m_RefreshTemplateTask, result, error)) return;

		m_IsRefreshingTemplate = false;
		if (result.has_value()) {
			m_CloseRefreshTemplatePopup = true;
			// Drop the cached preview so a new thumbnail from the project shows up.
			InvalidatePreview(result->PreviewImagePath);
			RefreshProjectTemplates();
		}
		else {
			m_RefreshTemplateError = error.empty() ? std::string("Updating the template failed.") : error;
		}
	}
}
