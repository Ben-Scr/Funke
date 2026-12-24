#pragma once
#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"

#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <span>

namespace Funke {
	class Scene;

	struct WorldOriginShift {
		glm::dvec3 OldOrigin{ 0.0 };
		glm::dvec3 NewOrigin{ 0.0 };
		uint32_t Epoch = 0;

		// Local coordinates taken before the shift, in the space after it.
		Vec3 Apply(const Vec3& local) const { return Vec3(glm::dvec3(local) - (NewOrigin - OldOrigin)); }
	};

	// Large 3D worlds: Transform3D, physics and audio hold floats near the origin of the running game ("local"), this
	// says where that origin lies in the whole world ("global"). A shift moves all of them together, so nothing moves in
	// the world. Contract and participants: Github-Docs/Documentation/Engine-Core/Coordinate-Precision.md.
	class FUNKE_API WorldOrigin {
	public:
		// Per axis. Whole metres up to here fit the int32 of a network packet.
		static constexpr double k_MaxCoordinate = 2'000'000'000.0;

		static const glm::dvec3& Get();
		// Counts the shifts; local coordinates taken under another epoch must be translated first.
		static uint32_t GetEpoch();
		static glm::dvec3 ToGlobal(const Vec3& local) { return Get() + glm::dvec3(local); }
		static Vec3 ToLocal(const glm::dvec3& global) { return Vec3(global - Get()); }

		// The game's origin moves there before the next frame's first fixed step; the last request of a frame counts.
		// Rounded to whole units, which keeps the shift exact. False outside Play mode, beyond k_MaxCoordinate or not finite.
		static bool Request(const glm::dvec3& origin);
		// Runs the pending request. The main loop calls it while no system, script or physics step runs.
		static bool ApplyPending();

		// Shifts these scenes at once, all or nothing.
		static bool ShiftNow(std::span<Scene* const> scenes, const glm::dvec3& origin);
		// A scene file is authored in global coordinates: brings freshly loaded content to the current origin.
		static void AdoptScene(Scene& scene);
		// The opposite, for content that will be loaded again.
		static void ReleaseScene(Scene& scene);
		// Back to zero without moving anything: Play mode ended.
		static void Reset();

		using ListenerHandle = uint32_t;
		// Called after everything moved. Code from a native script library must remove its listener before it unloads.
		static ListenerHandle AddListener(std::function<void(const WorldOriginShift&)> listener);
		static void RemoveListener(ListenerHandle handle);
	};
}
