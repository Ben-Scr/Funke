#include <Funke.hpp>
#include "UILauncher.hpp"
#include "Core/Application.hpp"
#include "Core/Version.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Packages/StaticPackages.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"

#include <SDL3/SDL_hints.h>

extern "C" FUNKE_UI_API int FunkePackage_OnLoad();
extern "C" FUNKE_UI_API void FunkePackage_OnUnload();

namespace Funke {
	class UILauncherApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config;
			config.WindowSpecification = WindowSpecification(1080, 720, "Funke Launcher " + std::string(FNK_VERSION), true, true, false);
			config.WindowSpecification.MonitorFraction = .7f;
			config.WindowSpecification.MinMonitorFraction = .45f;
			config.WindowSpecification.MinWidth = 720;
			config.WindowSpecification.MinHeight = 480;
			config.AutoCreateDefaultCamera2D = false;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePhysics2D = false;
			config.EnableGizmoRenderer = false;
			config.EnableFullscreenToggle = false;
			config.RunInBackground = true;
			config.SetWindowIcon = true;
			config.Vsync = true;
			return config;
		}

		void ConfigureScenes() override {
			SetIsPlaying(false);
			SceneManager::RegisterScene("UILauncher").WithoutDefaultCamera2D().SetAsStartupScene();
		}
		void Start() override {
			SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
			m_Layer = &PushOverlay<UILauncher>();
		}
		void OnQuit() override {
			if (m_Layer) m_Layer->Shutdown();
			ScreenCapture::WaitForWrites();
		}

	private:
		UILauncher* m_Layer = nullptr;
	};

	Application* CreateApplication() {
		Localization::Initialize();
		StaticPackages::Register({ "Funke.UI", nullptr, "Pkg.Funke.UI.Native", &FunkePackage_OnLoad, &FunkePackage_OnUnload });
		return new UILauncherApplication();
	}
}

#include <EntryPoint.hpp>
