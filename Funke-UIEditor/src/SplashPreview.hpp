#pragma once

#include "Graphics/ImageProcessing.hpp"
#include "Graphics/TextureManager.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/SplashAssetResolve.hpp"
#include "Serialization/Path.hpp"

#include <FunkeUI.hpp>
#include <WidgetTree.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Funke::UIEditor {
	// Plays the project's splash screen over the editor, laid out as the player draws it (RuntimeSplashLayer).
	class SplashPreview {
	public:
		using Settings = FunkeProject::SplashScreenSettings;

		static float TotalSeconds(const Settings& s) {
			return std::max(0.f, s.FadeInSeconds) + std::max(0.f, s.DurationSeconds) + std::max(0.f, s.FadeOutSeconds);
		}
		static float AlphaAt(const Settings& s, float seconds) {
			const float in = std::max(0.f, s.FadeInSeconds), hold = std::max(0.f, s.DurationSeconds), out = std::max(0.f, s.FadeOutSeconds);
			float alpha = 1;
			if (seconds < in) alpha = seconds / in;
			else if (seconds > in + hold) alpha = out > 0 ? 1 - (seconds - in - hold) / out : 0.f;
			return std::clamp(alpha, 0.f, 1.f);
		}

		bool IsActive() const { return m_Active; }

		void Start(const FunkeProject& project) {
			Stop();
			const auto custom = SplashAssetResolve::Resolve(project.SplashScreen.ImagePath, &project);
			m_DefaultLogo = custom.empty();
			m_Logo = Load(m_DefaultLogo ? SplashAssetResolve::DefaultLogoPath() : custom);
			m_Background = Load(SplashAssetResolve::Resolve(project.SplashScreen.BackgroundImagePath, &project));
			m_Elapsed = 0;
			m_Active = true;
		}

		void Stop() {
			for (auto* picture : { &m_Logo, &m_Background }) {
				if (picture->Texture) m_Retired.push_back(picture->Texture);
				*picture = {};
			}
			m_Active = false;
		}

		// Before the tree is built. True while the tree has to be built again.
		bool Update(const FunkeProject* project, float deltaSeconds) {
			// The last submitted tree no longer shows these.
			for (const auto texture : m_Retired) TextureManager::DestroyRuntimeTexture(texture);
			m_Retired.clear();
			if (!m_Active) return false;
			m_Elapsed += deltaSeconds;
			if (!project || m_Elapsed >= TotalSeconds(project->SplashScreen)) Stop();
			return true;
		}

		// Uses keys [first, first + 4).
		void Build(UI::WidgetTree& tree, UI::Key first, UI::Key parent, float width, float height, const FunkeProject& project) const {
			if (!m_Active || width <= 0 || height <= 0) return;
			using UI::Kind;
			using UI::Widget;
			const Settings& s = project.SplashScreen;
			const float alpha = AlphaAt(s, m_Elapsed), side = std::min(width, height);
			Widget back{ .Id = first, .Parent = parent, .Type = Kind::Stack };
			back.Background = Pack(s.BackgroundR, s.BackgroundG, s.BackgroundB, alpha);
			back.ZIndex = 9000;
			back.Options = UI::ExcludeSemantics;
			tree.Add(back);
			if (m_Background.Texture) {
				Widget image{ .Id = first + 1, .Parent = first, .Type = Kind::Image };
				image.Texture = m_Background.Texture;
				image.Fit = UI::ImageFit::Cover;
				image.Background = Pack(1, 1, 1, alpha);
				image.Options = UI::ExcludeSemantics;
				tree.Add(image);
			}
			if (m_Logo.Texture) {
				const float scale = std::min(side * .35f / m_Logo.Width, side * .35f / m_Logo.Height);
				float tint[3] = { 1, 1, 1 };
				if (m_DefaultLogo) SplashAssetResolve::DefaultLogoTint(s.BackgroundR, s.BackgroundG, s.BackgroundB, tint);
				Widget logo{ .Id = first + 2, .Parent = first, .Type = Kind::Image };
				logo.Texture = m_Logo.Texture;
				logo.Width = m_Logo.Width * scale;
				logo.Height = m_Logo.Height * scale;
				logo.X = (width - logo.Width) * .5f;
				logo.Y = height * .5f - logo.Height * .65f;
				logo.Background = Pack(tint[0], tint[1], tint[2], alpha);
				logo.Options = UI::ExcludeSemantics;
				tree.Add(logo);
			}
			const auto subtitle = s.CustomText.empty() ? SplashAssetResolve::DefaultSubtitleLine() : s.CustomText;
			Widget text{ .Id = first + 3, .Parent = first, .Type = Kind::Text };
			text.Y = height * .5f + side * .18f;
			text.Height = -1;
			text.FontSize = s.FontSize > 0 ? s.FontSize : 15.f;
			text.Align = UI::TextAlign::Center;
			text.Foreground = Pack(s.FontColorR, s.FontColorG, s.FontColorB, alpha);
			text.Options = UI::ExcludeSemantics;
			tree.Add(text, subtitle);
		}

	private:
		struct Picture { uint64_t Texture = 0; float Width = 0, Height = 0; };

		static uint32_t Pack(float r, float g, float b, float a) {
			const auto byte = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
			return byte(r) << 24 | byte(g) << 16 | byte(b) << 8 | byte(a);
		}

		static Picture Load(const std::string& path) {
			if (path.empty()) return {};
			auto image = ImageProcessing::LoadFile(Path::FromUtf8(path));
			if (!image || image->Width <= 0 || image->Height <= 0) return {};
			constexpr float k_MaxSide = 2048;
			if (const float fit = k_MaxSide / float(std::max(image->Width, image->Height)); fit < 1)
				if (auto smaller = ImageProcessing::Resize(*image, std::max(1, int(image->Width * fit)), std::max(1, int(image->Height * fit)))) image = std::move(smaller);
			return { TextureManager::CreateRuntimeTexture(image->Width, image->Height, image->Pixels, Filter::Bilinear), float(image->Width), float(image->Height) };
		}

		Picture m_Logo, m_Background;
		std::vector<uint64_t> m_Retired;
		float m_Elapsed = 0;
		bool m_Active = false, m_DefaultLogo = false;
	};
}
