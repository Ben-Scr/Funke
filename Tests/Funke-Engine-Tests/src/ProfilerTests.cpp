// Tests for Funke::Profiler (ring buffer, avg/min/max, sampling-rate cadence, gates, per-module enable/disable).

#include <doctest/doctest.h>

#ifdef FUNKE_PROFILER_ENABLED

#include "Profiling/Profiler.hpp"
#include "../../../Funke-EditorCore/src/Editor/ApplicationEditorAccess.hpp"

#include <chrono>
#include <thread>

using namespace Funke;

namespace {
	void ResetProfiler() {
		Profiler::Shutdown();
		Profiler::Initialize();
		Profiler::SetSamplingHz(0); // 0 = unlimited; lets every push land
		Profiler::SetTrackingSpan(8);
		Profiler::SetPanelVisible(true);
		Profiler::SetBackgroundTracking(false);
	}
} // namespace

TEST_CASE("Profiler — push records value and updates avg/min/max") {
	ResetProfiler();

	Profiler::PushValue("Physics", 10.0f);
	Profiler::PushValue("Physics", 20.0f);
	Profiler::PushValue("Physics", 30.0f);

	const ProfilerModule* m = Profiler::Find("Physics");
	REQUIRE(m != nullptr);
	CHECK(m->Count == 3);
	CHECK(m->CurrentValue == doctest::Approx(30.0f));
	CHECK(m->MinValue == doctest::Approx(10.0f));
	CHECK(m->MaxValue == doctest::Approx(30.0f));
	CHECK(m->AvgValue == doctest::Approx(20.0f));
}

TEST_CASE("Profiler — ring buffer wraps and avg follows the window") {
	ResetProfiler();

	// Span = 8. Push 10 samples; expect the oldest two (1, 2) to fall out
	// and the avg to be the mean of the last 8 (3..10 = 6.5).
	for (int i = 1; i <= 10; ++i) {
		Profiler::PushValue("Physics", float(i));
	}

	const ProfilerModule* m = Profiler::Find("Physics");
	REQUIRE(m != nullptr);
	CHECK(m->Count == 8);
	CHECK(m->CurrentValue == doctest::Approx(10.0f));
	CHECK(m->MinValue == doctest::Approx(3.0f));
	CHECK(m->MaxValue == doctest::Approx(10.0f));
	CHECK(m->AvgValue == doctest::Approx(6.5f));
}

TEST_CASE("Profiler preserves extrema on repeated samples and reuses snapshot storage") {
	ResetProfiler();
	auto* module = Profiler::Find("Physics");
	REQUIRE(module);
	for (int i = 0; i < 32; ++i) Profiler::PushValue("Physics", 5.0f);
	CHECK(module->MinValue == 5.0f);
	CHECK(module->MaxValue == 5.0f);
	Profiler::PushValue("Physics", -3.0f);
	Profiler::PushValue("Physics", 7.0f);
	for (int i = 0; i < 6; ++i) Profiler::PushValue("Physics", 5.0f);
	CHECK(module->MinValue == -3.0f);
	CHECK(module->MaxValue == 7.0f);
	Profiler::PushValue("Physics", -3.0f);
	Profiler::PushValue("Physics", 5.0f);
	CHECK(module->MinValue == -3.0f);
	CHECK(module->MaxValue == 5.0f);
	std::vector<ProfilerModule> snapshot;
	Profiler::AllModules(snapshot);
	REQUIRE_FALSE(snapshot.empty());
	const auto* samples = snapshot.front().Samples.data();
	Profiler::PushFrameDelta(0.01f);
	Profiler::AllModules(snapshot);
	CHECK(snapshot.front().Samples.data() == samples);
	CHECK(snapshot.front().CurrentValue == doctest::Approx(10.0f));
}

TEST_CASE("Profiler — disabling a module clears its ring buffer") {
	ResetProfiler();

	Profiler::PushValue("Physics", 5.0f);
	Profiler::PushValue("Physics", 10.0f);
	REQUIRE(Profiler::Find("Physics")->Count == 2);

	Profiler::SetModuleEnabled("Physics", false);
	const ProfilerModule* m = Profiler::Find("Physics");
	REQUIRE(m != nullptr);
	CHECK_FALSE(m->Enabled);
	CHECK(m->Count == 0);
	CHECK(m->CurrentValue == doctest::Approx(0.0f));

	// Pushes while disabled are dropped — re-enabling shouldn't suddenly
	// reveal "buffered" data.
	Profiler::PushValue("Physics", 99.0f);
	CHECK(Profiler::Find("Physics")->Count == 0);

	Profiler::SetModuleEnabled("Physics", true);
	Profiler::PushValue("Physics", 7.0f);
	CHECK(Profiler::Find("Physics")->Count == 1);
	CHECK(Profiler::Find("Physics")->CurrentValue == doctest::Approx(7.0f));
}

TEST_CASE("Profiler — gates: panel hidden + background off => no collection") {
	ResetProfiler();
	Profiler::SetPanelVisible(false);
	Profiler::SetBackgroundTracking(false);
	REQUIRE_FALSE(Profiler::IsCollecting());

	Profiler::PushValue("Physics", 42.0f);
	CHECK(Profiler::Find("Physics")->Count == 0);

	SUBCASE("background tracking unlocks collection") {
		Profiler::SetBackgroundTracking(true);
		REQUIRE(Profiler::IsCollecting());
		Profiler::PushValue("Physics", 17.0f);
		CHECK(Profiler::Find("Physics")->Count == 1);
		CHECK(Profiler::Find("Physics")->CurrentValue == doctest::Approx(17.0f));
	}

	SUBCASE("panel-visible unlocks collection") {
		Profiler::SetPanelVisible(true);
		REQUIRE(Profiler::IsCollecting());
		Profiler::PushValue("Physics", 23.0f);
		CHECK(Profiler::Find("Physics")->Count == 1);
		CHECK(Profiler::Find("Physics")->CurrentValue == doctest::Approx(23.0f));
	}
}

TEST_CASE("Profiler — sampling rate gate drops pushes below cadence") {
	ResetProfiler();

	Profiler::SetSamplingHz(10);

	const auto loopStart = std::chrono::steady_clock::now();
	for (int i = 0; i < 100000; ++i) {
		Profiler::PushValue("Physics", 1.0f);
	}
	const auto loopMs = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - loopStart).count();

	const size_t countAfterBurst = Profiler::Find("Physics")->Count;
	CHECK(countAfterBurst >= 1);            // first push always lands (cold gate)
	CHECK(countAfterBurst <= size_t(loopMs / 100 + 2)); // upper bound: one per ~100ms + slack

	// Sleep past the interval and push exactly one more — that one MUST
	// land regardless of what the burst did.
	std::this_thread::sleep_for(std::chrono::milliseconds(150));
	Profiler::PushValue("Physics", 42.0f);
	const ProfilerModule* m = Profiler::Find("Physics");
	CHECK(m->Count == countAfterBurst + 1);
	CHECK(m->CurrentValue == doctest::Approx(42.0f));
}

TEST_CASE("Profiler — PushFrameDelta populates Frame Time") {
	ResetProfiler();

	Profiler::PushFrameDelta(1.0f / 60.0f);

	const ProfilerModule* frame = Profiler::Find("Frame Time");
	REQUIRE(frame != nullptr);
	CHECK(frame->CurrentValue == doctest::Approx(16.6667f).epsilon(0.001));
}

TEST_CASE("Profiler — unregistered module names are ignored, not asserted") {
	ResetProfiler();

	Profiler::PushValue("NotARealModule", 99.0f);
	CHECK(Profiler::Find("NotARealModule") == nullptr);
}

TEST_CASE("Profiler Renderer3D scopes record samples across reinitialization") {
	const char* names[] = {
		"Renderer3D.RenderScene", "Renderer3D.Cull", "Renderer3D.SkinningPose",
		"Renderer3D.SkinningFallback", "Renderer3D.SkinningDispatch",
		"Renderer3D.Shadows", "Renderer3D.Sky", "Renderer3D.Particles"
	};
	for (int cycle = 0; cycle < 2; ++cycle) {
		ResetProfiler();
		const size_t moduleCount = Profiler::AllModules().size();
		for (const char* name : names) {
			CAPTURE(name);
			const ProfilerModule* module = Profiler::Find(name);
			REQUIRE(module != nullptr);
			CHECK(module->Count == 0);
			CHECK(Profiler::Register(name) == module);
			Profiler::PushSample(name, 2.5f);
			CHECK(module->Count == 1);
			CHECK(module->CurrentValue == doctest::Approx(2.5f));
		}
		CHECK(Profiler::AllModules().size() == moduleCount);
		Profiler::Shutdown();
		for (const char* name : names) CHECK(Profiler::Find(name) == nullptr);
	}
}

TEST_CASE("Profiler — SetTrackingSpan reshapes ring buffer and clears state") {
	ResetProfiler();

	for (int i = 0; i < 5; ++i) Profiler::PushValue("Physics", float(i));
	REQUIRE(Profiler::Find("Physics")->Count == 5);

	Profiler::SetTrackingSpan(16);
	const ProfilerModule* m = Profiler::Find("Physics");
	REQUIRE(m != nullptr);
	CHECK(m->Samples.size() == 16);
	CHECK(m->Count == 0); // resize discards prior samples — graph would otherwise show at wrong scale
}

TEST_CASE("Profiler frame capture sums views and threads without changing panel gates") {
	ResetProfiler();
	Profiler::SetPanelVisible(false);
	Profiler::SetModuleEnabled("Physics", false);
	Profiler::SetSamplingHz(1);
	Profiler::SetFrameCaptureEnabled(true);
	REQUIRE(Profiler::IsArmed());
	std::thread worker([] { for (int i = 0; i < 40; ++i) Profiler::PushSample("Physics", .5f); });
	for (int i = 0; i < 60; ++i) Profiler::PushSample("Physics", 1.0f);
	worker.join();
	std::vector<ProfilerFrameSample> samples;
	Profiler::ConsumeFrameSamples(samples);
	bool found = false;
	for (const auto& sample : samples) if (sample.Name == "Physics") {
		found = true;
		CHECK(sample.Calls == 100);
		CHECK(sample.Sum == doctest::Approx(80.0));
	}
	CHECK(found);
	CHECK(Profiler::Find("Physics")->Count == 0);
	Profiler::ConsumeFrameSamples(samples);
	for (const auto& sample : samples) { CHECK(sample.Calls == 0); CHECK(sample.Sum == 0); }
	Profiler::Register("Late view");
	Profiler::PushSample("Late view", 3.0f);
	Profiler::ConsumeFrameSamples(samples);
	CHECK(samples.back().Name == "Late view");
	CHECK(samples.back().Calls == 1);
	CHECK(samples.back().Sum == doctest::Approx(3.0));
	Profiler::SetFrameCaptureEnabled(false);
	CHECK_FALSE(Profiler::IsArmed());
	Profiler::Initialize();
	CHECK_FALSE(Profiler::IsFrameCaptureEnabled());
}

TEST_CASE("Profiler panel freezes during editor play pause while diagnostic frames continue") {
	Application app;
	ResetProfiler();
	Application::SetIsPlaying(true);
	Profiler::PushSample("Physics", 1.0f);
	REQUIRE(Profiler::Find("Physics")->Count == 1);
	ApplicationEditorAccess::SetPlaymodePaused(true);
	CHECK(Application::IsGameplayPaused());
	CHECK_FALSE(Application::IsPaused());
	CHECK_FALSE(Profiler::IsCollecting());
	Profiler::SetFrameCaptureEnabled(true);
	Profiler::PushSample("Physics", 2.0f);
	CHECK(Profiler::Find("Physics")->Count == 1);
	std::vector<ProfilerFrameSample> samples;
	Profiler::ConsumeFrameSamples(samples);
	for (const auto& sample : samples) if (sample.Name == "Physics") {
		CHECK(sample.Calls == 1);
		CHECK(sample.Sum == 2.0);
	}
	ApplicationEditorAccess::SetPlaymodePaused(false);
	CHECK(Profiler::IsCollecting());
	Profiler::PushSample("Physics", 3.0f);
	CHECK(Profiler::Find("Physics")->Count == 2);
	Profiler::SetFrameCaptureEnabled(false);
}

#endif // FUNKE_PROFILER_ENABLED
