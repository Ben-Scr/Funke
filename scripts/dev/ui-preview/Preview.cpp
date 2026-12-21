#include <Funke.hpp>
#include "Core/Application.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/TextureManager.hpp"
#include "Packages/StaticPackages.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/Path.hpp"
#include "FunkeUIKit.hpp"

#include <filesystem>
#include <cstdlib>
#include <stdexcept>

#define FUNKE_CUSTOM_MAIN
#include <EntryPoint.hpp>

extern "C" __declspec(dllimport) int FunkePackage_OnLoad();
extern "C" __declspec(dllimport) void FunkePackage_OnUnload();

namespace Preview {
	using namespace Funke::UI;
	namespace Kit = Funke::UI::Kit;
	constexpr float k_Margin = 40;
	constexpr Key k_Root = 1, k_Content = 2, k_Control = 100;

	struct Canvas {
		Document& Doc;
		const Kit::Palette& Palette;
		float Width, Height;
		WidgetTree Tree;
		uint64_t Texture = 0;
		Key OpenDropdown = 0;

		void Reset() {
			Tree.Clear();
			Tree.Add({ .Id = k_Root, .Type = Kind::Stack });
			Kit::AddBackdrop(Tree, 10, k_Root, Palette);
			Tree.Add({ .Id = k_Content, .Parent = k_Root, .Type = Kind::Stack, .Padding = k_Margin });
		}

		void Submit() {
			if (!Tree.Submit(Doc)) throw std::runtime_error("Invalid preview widget tree");
			Doc.Layout(Width, Height);
		}

		// Controls such as lists and graphs need a measured viewport before building their visible items.
		void Show(Kit::Control& control) {
			control.Apply(Palette);
			for (int pass = 0; pass < 2; ++pass) {
				control.Build(Tree, k_Content);
				control.BuildPopup(Tree, k_Root);
				Submit();
				control.Update(Doc, 0);
				Reset();
			}
			control.Build(Tree, k_Content);
			control.BuildPopup(Tree, k_Root);
		}

		void Image() {
			const auto image = Funke::ImageProcessing::LoadFile(Funke::Path::FromUtf8(
				Funke::Path::ResolveFunkeAssets("Textures")) / "icon_256.png");
			if (!image) throw std::runtime_error("Missing built-in preview image");
			Texture = Funke::TextureManager::CreateRuntimeTexture(image->Width, image->Height, image->Pixels, Funke::Filter::Bilinear);
			if (!Texture) throw std::runtime_error("Could not upload preview image");
			Tree.Add({ .Id = k_Control, .Parent = k_Content, .Texture = Texture, .Type = Kind::Image });
		}
	};

	struct Sample {
		const char* Name;
		int Width, Height;
		void (*Build)(Canvas&);
	};
}

#include "Samples.hpp"

namespace Preview {
	const Sample* g_Sample = nullptr;
	Kit::Palette g_Palette;
	int g_Scale = 2;
	std::filesystem::path g_Output;

	class App final : public Funke::Application {
	public:
		Funke::ApplicationConfig GetConfiguration() const override {
			Funke::ApplicationConfig config;
			config.WindowSpecification = Funke::WindowSpecification(int(m_Width * g_Scale), int(m_Height * g_Scale), "Funke.UI Preview");
			config.EnableScripting = config.EnableAudio = config.EnablePhysics2D = config.AutoCreateDefaultCamera2D = false;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			return config;
		}

		void ConfigureScenes() override {
			Funke::SceneManager::RegisterScene("Preview").WithoutDefaultCamera2D().SetAsStartupScene();
		}

		void Update() override {
			if (!m_Doc) {
				auto scene = Funke::SceneManager::GetLoadedScene("Preview").lock();
				if (!scene || !scene->IsLoaded()) return;
				m_Doc = Mount(*scene);
				if (!m_Doc || !SetScaling(*m_Doc, { ScaleMode::Fixed, float(g_Scale) }))
					throw std::runtime_error("Could not mount preview");
				m_Doc->SetTheme(g_Palette.ToTheme());
				Canvas canvas{ *m_Doc, g_Palette, m_Width, m_Height };
				canvas.Reset();
				g_Sample->Build(canvas);
				m_Texture = canvas.Texture;
				Kit::Liquefy(canvas.Tree, g_Palette);
				canvas.Submit();
				if (canvas.OpenDropdown && !m_Doc->SetDropdownOpen(canvas.OpenDropdown, true))
					throw std::runtime_error("Could not open dropdown");
			}
			// Allow glyphs and textures to reach the GPU before capturing.
			if (++m_Frame == 16) Funke::ScreenCapture::Request(Funke::Path::ToUtf8(g_Output));
			if (m_Frame > 18 && !Funke::ScreenCapture::HasPending()) Quit();
		}

		void OnQuit() override {
			Funke::ScreenCapture::WaitForWrites();
			if (m_Doc) Unmount(*m_Doc);
			if (m_Texture) Funke::TextureManager::DestroyRuntimeTexture(m_Texture);
		}

	private:
		float m_Width = g_Sample->Width + 2 * k_Margin, m_Height = g_Sample->Height + 2 * k_Margin;
		Document* m_Doc = nullptr;
		uint64_t m_Texture = 0;
		int m_Frame = 0;
	};
}

Funke::Application* Funke::CreateApplication() {
	StaticPackages::Register({ "Funke.UI", nullptr, "Pkg.Funke.UI.Native", &FunkePackage_OnLoad, &FunkePackage_OnUnload });
	return new Preview::App();
}

int main(int argc, char** argv) {
	using namespace Preview;
	if (argc == 2 && std::string_view(argv[1]) == "--list") {
		for (const auto& sample : k_Samples) std::puts(sample.Name);
		return 0;
	}
	if (argc < 5) return 2;
	for (const auto& sample : k_Samples)
		if (!_stricmp(sample.Name, argv[1])) g_Sample = &sample;
	if (!g_Sample) {
		std::fprintf(stderr, "Unknown preview '%s'. Use -List to see available names.\n", argv[1]);
		return 2;
	}
	if (!_stricmp(argv[2], "Dark")) g_Palette = Kit::Palette::Dark();
	else if (!_stricmp(argv[2], "Light")) g_Palette = Kit::Palette::Light();
	else if (!_stricmp(argv[2], "EditorDark")) g_Palette = Kit::Palette::FunkeEditorDark();
	else if (!_stricmp(argv[2], "EditorLight")) g_Palette = Kit::Palette::FunkeEditorLight();
	else if (!_stricmp(argv[2], "Liquid")) g_Palette = Kit::Palette::FunkeEditorLiquid();
	else return 2;
	g_Scale = std::atoi(argv[3]);
	if (g_Scale < 1 || g_Scale > 3) return 2;
	g_Output = std::filesystem::absolute(argv[4]);
	return FunkeRuntimeMain(argc, argv);
}
