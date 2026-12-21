#pragma once
#include "Systems/LauncherController.hpp"
#include "Gui/SplashScreen.hpp"

struct ImGuiListClipper;

namespace Funke {
	class LauncherLayer final : public LauncherController {
	public:
		using LauncherController::LauncherController;
		void OnAttach(Application& app) override;
		void OnDetach(Application& app) override;
		void OnPreRender(Application& app) override;

	private:
		void InvalidatePreview(const std::string& path) override { m_ProjectThumbnails.erase(path); }
		void RenderLauncherPanel();
		void RenderSidebar();
		void RenderMyProjectsTab();
		void RenderPrerequisiteBanner();
		void RenderAssetLibraryTab();
		void RenderAssetLibraryDetailModal();
		void RenderAssetLibraryTrustModal();
		void RenderAssetLibraryDoneModal();
		void RenderProjectList();
		void BeginProjectRows(ImGuiListClipper& clipper, const LauncherProjectView::Entries& projects,
			size_t columns, float stride);
		void RenderProjectRows(const std::vector<const LauncherProjectEntry*>& projects, std::string& removePath);
		void RenderProjectGrid(const std::vector<const LauncherProjectEntry*>& projects, std::string& removePath);
		void RenderProjectContextMenu(const LauncherProjectEntry& entry, size_t index, std::string& removePath);
		void RenderNewProjectPage();
		void RenderNewProjectForm(float width);
		void RenderDeleteProjectPopups();
		void RenderSettingsPage();
		void RenderProjectInfoPopup();
		void RenderErrorPopup();
		void RenderLanguageRestartModal();
		void RenderRenameProjectPopup();
		void RenderDuplicateProjectPopup();
		void RenderTemplatePicker();
		void RenderSaveTemplatePopup();
		static void RenderTemplateTaskProgress(TemplateTaskState& task);
		void RenderDeleteTemplatePopup();
		void RenderTemplatesTab();
		void RenderTemplateTiles(const std::vector<const ProjectTemplate*>& templates);
		void RenderTemplateContextMenu(const ProjectTemplate& projectTemplate);
		void RenderEditTemplatePopup();
		void RenderRefreshTemplatePopup();
		const Texture2D* GetCachedImage(const std::string& filePath);
		void ApplyLauncherThemeIfNeeded();

		struct ThumbnailDecode {
			std::string Path;
			std::filesystem::file_time_type Stamp{};
			std::future<std::unique_ptr<ImageData>> Image;
		};
		void PumpThumbnailDecodes();
		std::array<ThumbnailDecode, 2> m_ThumbnailDecodes;
		size_t m_NextThumbnailDecode = 0;

		struct ProjectThumbnail {
			Texture2D Texture;
			int LastUsedFrame = -1;
			const ThumbnailDecode* Pending = nullptr;
			std::filesystem::file_time_type Stamp{};
			std::chrono::steady_clock::time_point CheckedAt{};
		};
		std::unordered_map<std::string, ProjectThumbnail> m_ProjectThumbnails;
		bool m_TrimThumbnails = false;
		int m_LastThumbnailRefreshFrame = -1;
		Texture2D m_LogoTexture;
		bool m_LogoLoadAttempted = false;
		// Startup splash + deferred heavy startup (registry scan) that runs
		// behind it, so the splash holds until the launcher is actually ready.
		EditorRuntime::SplashScreen m_Splash;
	};
}
