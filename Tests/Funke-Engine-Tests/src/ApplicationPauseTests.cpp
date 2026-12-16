#include <doctest/doctest.h>

#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Scene/SceneManager.hpp"

#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace Funke;

namespace {
	class PauseBoundaryTestApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config = ApplicationConfig::Headless();
			config.EnablePhysics2D = false;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}

		void ConfigureScenes() override {
			SceneManager::RegisterScene("Pause Boundary").SetAsStartupScene();
		}

		void Update() override {
			Sequence += 'U';
			++UpdateCount;
			if (UpdateCount == 1) {
				StartupCompleteAtPause = Application::IsStartupLoadComplete();
				Application::Pause(true);
				PauseReportedInUpdate = Application::IsPaused();
			}
			else {
				Application::Quit();
			}
		}

		void OnPaused() override {
			Sequence += 'P';
			++PausedCount;
			Application::Pause(false);
		}

		std::string Sequence;
		int UpdateCount = 0;
		int PausedCount = 0;
		bool StartupCompleteAtPause = false;
		bool PauseReportedInUpdate = false;
	};

	// Starts the game clock in the middle of frame 2 after slow "loading" work, like editor Play mode entry does.
	class GameClockTestApplication final : public Application {
	public:
		explicit GameClockTestApplication(float fixedStepAtStart) : m_FixedStepAtStart(fixedStepAtStart) {}

		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config = ApplicationConfig::Headless();
			config.EnablePhysics2D = false;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}

		void ConfigureScenes() override {
			SceneManager::RegisterScene("Game Clock").SetAsStartupScene();
		}

		void Update() override {
			Deltas.push_back(Time::GetDeltaTime());
			if (Deltas.size() == 2) {
				std::this_thread::sleep_for(std::chrono::milliseconds(150));
				if (m_FixedStepAtStart > 0.0f) RunAutomation::SetFixedStepOverride(m_FixedStepAtStart);
				Application::StartGameClock();
				DeltaAfterStart = Time::GetDeltaTime();
				TimeSinceStartupAfterStart = Time::GetTimeSinceStartup();
			}
			if (Deltas.size() == 4) Application::Quit();
		}

		std::vector<float> Deltas;
		float DeltaAfterStart = -1.0f;
		float TimeSinceStartupAfterStart = -1.0f;

	private:
		float m_FixedStepAtStart = 0.0f;
	};
}

TEST_CASE("Game clock started mid-frame gives every played frame the fixed step") {
	constexpr float k_Step = 1.0f / 60.0f;
	GameClockTestApplication application(k_Step);
	application.Run();
	RunAutomation::SetFixedStepOverride(0.0f);

	REQUIRE(application.Deltas.size() == 4);
	CHECK(application.DeltaAfterStart == k_Step);
	CHECK(application.TimeSinceStartupAfterStart == 0.0f);
	CHECK(application.Deltas[2] == k_Step);
	CHECK(application.Deltas[3] == k_Step);
}

TEST_CASE("Game clock started mid-frame keeps the start work out of the next delta") {
	GameClockTestApplication application(0.0f);
	application.Run();

	REQUIRE(application.Deltas.size() == 4);
	// Frame 3 would otherwise measure the 150 ms of start work.
	CHECK(application.Deltas[2] == application.DeltaAfterStart);
	CHECK(application.Deltas[2] > 0.0f);
	CHECK(application.Deltas[2] < 0.1f);
	CHECK(application.Deltas[3] < 0.1f);
}

TEST_CASE("Application pause changes take effect on frame boundaries") {
	PauseBoundaryTestApplication application;
	application.Run();

	CHECK(application.Sequence == "UPU");
	CHECK(application.UpdateCount == 2);
	CHECK(application.PausedCount == 1);
	CHECK(application.StartupCompleteAtPause);
	CHECK(application.PauseReportedInUpdate);
}
