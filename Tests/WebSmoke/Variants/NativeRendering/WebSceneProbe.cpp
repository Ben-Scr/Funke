#include <Funke/Scripting.hpp>
#include <Core/Application.hpp>
#include <DevTools/RunAutomation.hpp>
#include <Graphics/Renderer3D.hpp>
#include <Math/Random.hpp>

#include <cstdio>

using namespace Funke;

namespace {
	constexpr int k_Freeze = 120;
	constexpr int k_Fade = 124;
}

class WebFountain : public NativeScript {
public:
	void Start() override {
		auto& emitter = GetComponent<ParticleSystem3DComponent>();
		m_Mode = emitter.Simulation;
		emitter.Simulation = ParticleSimulation3D::Cpu;
	}

	void Update() override {
		auto& emitter = GetComponent<ParticleSystem3DComponent>();
		++m_Frame;
		if (m_Frame == 2) {
			// Start both emitters after the clock and random seed have been set.
			emitter.Simulation = m_Mode;
			emitter.Restart();
		}
		if (m_Frame == k_Freeze) emitter.Pause();
		if (m_Frame == k_Fade) emitter.SoftFadeDistance = 1.5f;
		if (m_Frame == 134) emitter.SoftFadeDistance = 0.0f;
		if (m_Frame == 32 || m_Frame == k_Freeze || m_Frame == k_Fade || m_Frame == 132 || m_Frame == 136) {
			std::printf("FOUNTAIN %d %d %zu %.6f\n", m_Frame, int(emitter.RunsOnGpu()),
				emitter.GetParticleCount(), Time::GetDeltaTime());
		}
	}

private:
	ParticleSimulation3D m_Mode = ParticleSimulation3D::Cpu;
	int m_Frame = 0;
};

REGISTER_SCRIPT(WebFountain)

class WebMorph : public NativeScript {
public:
	void Update() override {
		if (++m_Frame == 64) GetComponent<SkinnedMeshRendererComponent>().SetMorphWeight("smile", 1.2f);
	}

private:
	int m_Frame = 0;
};

REGISTER_SCRIPT(WebMorph)

class WebSceneProbe : public NativeScript {
public:
	void Start() override {
		RunAutomation::SetFixedStepOverride(1.0f / 60.0f);
		Random::SetSeed(9427);
	}

	void Update() override {
		auto& app = *Application::GetInstance();
		auto& renderer = *app.GetRenderer3D();
		++m_Frame;
		if (m_Frame == 128) {
			auto settings = app.GetRequestedGraphicsSettings();
			settings.AntiAliasing = AntiAliasingMode::MSAA4x;
			app.ApplyGraphicsSettings(settings);
		}
		// Replace a hit with a miss, then a miss with a hit, before polling the earlier request.
		if (m_Frame == 81 || m_Frame == 97) {
			Request(renderer, m_Frame == 81);
		} else {
			if (m_Request) {
				SurfacePickResult result;
				const auto status = renderer.PollSurfacePick(result);
				std::printf("PICK %d %d %d %zu %zu %.3f\n", m_Request, m_Frame - m_Request, int(status),
					result.Candidates.size(), result.Hits.size(), result.Hits.empty() ? -1.0f : result.Hits.front().WorldPosition.y);
				if (status != SurfacePickStatus::Pending) m_Request = 0;
			}
			if (m_Frame == 16 || m_Frame == 40 || m_Frame == 60 || m_Frame == 80 || m_Frame == 96 || m_Frame == 132)
				Request(renderer, m_Frame == 60 || m_Frame == 96);
		}
		std::printf("WEBSCENE %d\n", m_Frame);
		if (m_Frame == 150) Application::Quit();
	}

private:
	void Request(Renderer3D& renderer, bool miss) {
		m_Request = m_Frame;
		renderer.RequestSurfacePick(*GetScene(), { miss ? 0.8f : 0.0f, 0.0f });
	}

	int m_Frame = 0;
	int m_Request = 0;
};

REGISTER_SCRIPT(WebSceneProbe)
