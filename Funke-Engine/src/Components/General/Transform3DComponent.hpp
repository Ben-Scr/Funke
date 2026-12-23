#pragma once
#include "Core/Export.hpp"
#include "Collections/Vec2.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cmath>

namespace Funke {

	// Position/Rotation/Scale are local (relative to the parent's Transform3D); Rotation is Euler degrees (pitch, yaw, roll).
	struct FUNKE_API Transform3DComponent {
		Vec3 Position{ 0.0f, 0.0f, 0.0f };
		Vec3 Rotation{ 0.0f, 0.0f, 0.0f };
		Vec3 Scale{ 1.0f, 1.0f, 1.0f };

		// Runtime: written by Transform3DHierarchySystem, never serialized.
		glm::mat4 WorldMatrix{ 1.0f };

		glm::quat GetLocalRotationQuat() const { return glm::quat(glm::radians(Rotation)); }
		void SetLocalRotationQuat(const glm::quat& rotation) { Rotation = ToEulerDegrees(rotation); }
		// Exact at a yaw of +-90 degrees too, where glm::eulerAngles takes pitch and roll from rounding noise.
		// Inline: builds without Funke.3D leave out the .cpp, but AnimationBinding still needs it.
		static Vec3 ToEulerDegrees(const glm::quat& rotation) {
			const glm::quat q = glm::normalize(rotation);
			const float sine = 2.0f * (q.w * q.y - q.x * q.z);
			if (std::abs(sine) < 0.9999995f) {
				return glm::degrees(glm::eulerAngles(q));
			}
			// Pitch and roll turn about the same axis here: all of it goes into pitch.
			return { glm::degrees(2.0f * std::atan2(q.x, q.w)), std::copysign(90.0f, sine), 0.0f };
		}

		glm::mat4 GetLocalMatrix() const;
		// Recomputes only when Position/Rotation/Scale changed; the hierarchy pass runs several times per frame.
		const glm::mat4& GetCachedLocalMatrix();

		Vec3 GetWorldPosition() const { return Vec3(WorldMatrix[3]); }
		// Right-handed, -Z forward (glm/WebGPU camera convention).
		Vec3 Forward() const { return glm::normalize(-Vec3(WorldMatrix[2])); }
		Vec3 Right() const { return glm::normalize(Vec3(WorldMatrix[0])); }
		Vec3 Up() const { return glm::normalize(Vec3(WorldMatrix[1])); }

		// Splits a matrix into position, Euler degrees and scale (no shear).
		static void Decompose(const glm::mat4& matrix, Vec3& outPosition, Vec3& outRotationDegrees, Vec3& outScale);

		// Runtime cache for GetCachedLocalMatrix, never serialized.
		glm::mat4 CachedLocalMatrix{ 1.0f };
		Vec3 CachedPosition{ 0.0f };
		Vec3 CachedRotation{ 0.0f };
		Vec3 CachedScale{ 0.0f };
		bool CachedLocalValid = false;
		// Changes whenever the hierarchy pass writes WorldMatrix; 0 while it has not reached this transform.
		uint32_t WorldVersion = 0;
	};

}
