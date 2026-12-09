#include "pch.hpp"
#include "Editor/EditorCamera3D.hpp"

#include <algorithm>
#include <cmath>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Funke {
	namespace {
		constexpr float k_OrbitDegreesPerPixel = 0.25f;
		constexpr float k_PanPerPixel = 0.0016f;
		constexpr float k_MinDistance = 0.05f;
		constexpr float k_MaxDistance = 5000.0f;

		glm::quat Orientation(float yawDegrees, float pitchDegrees) {
			return glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f))
				* glm::angleAxis(glm::radians(pitchDegrees), glm::vec3(1.0f, 0.0f, 0.0f));
		}
	}

	void EditorCamera3D::SetSettings(const EditorCamera3DSettings& settings) {
		m_Settings = settings;
		m_Settings.Sanitize();
	}

	void EditorCamera3D::Update(float deltaTime, const Input& input) {
		const glm::vec3 position = GetPosition();
		const glm::quat previousOrientation = Orientation(m_YawDegrees, m_PitchDegrees);
		if (input.Look) {
			const float sensitivity = k_OrbitDegreesPerPixel * m_Settings.LookSensitivity;
			m_YawDegrees -= input.MouseDelta.x * sensitivity * (m_Settings.InvertLookX ? -1.0f : 1.0f);
			m_PitchDegrees = std::clamp(m_PitchDegrees - input.MouseDelta.y * sensitivity
				* (m_Settings.InvertLookY ? -1.0f : 1.0f), -89.0f, 89.0f);
		}

		const glm::quat orientation = Orientation(m_YawDegrees, m_PitchDegrees);
		const glm::vec3 right = orientation * glm::vec3(1.0f, 0.0f, 0.0f);
		const glm::vec3 up = orientation * glm::vec3(0.0f, 1.0f, 0.0f);
		const glm::vec3 forward = orientation * glm::vec3(0.0f, 0.0f, -1.0f);

		if (input.Look) {
			const EditorCamera3DNavigationMode mode = ResolveNavigationMode(input);
			if (mode == EditorCamera3DNavigationMode::Fly) {
				// Keep the eye fixed while the focus follows the new viewing direction.
				m_Focus = position + forward * m_Distance;
			}
			else if (m_Settings.NavigationMode == EditorCamera3DNavigationMode::Auto) {
				// Swing the eye around the selection by the same rotation as the view, so nothing snaps.
				const glm::vec3 pivot = *input.SelectionPivot;
				const glm::quat rotation = orientation * glm::inverse(previousOrientation);
				m_Focus = pivot + rotation * (position - pivot) + forward * m_Distance;
			}
			const glm::vec3 flyUp = m_Settings.FlyWorldUp ? glm::vec3(0.0f, 1.0f, 0.0f) : up;
			const glm::vec3 direction = right * input.Fly.x + flyUp * input.Fly.y + forward * input.Fly.z;
			if (glm::dot(direction, direction) > 0.0f) {
				const float distanceScale = m_Settings.ScaleSpeedWithDistance ? std::max(m_Distance, 1.0f) / 10.0f : 1.0f;
				const float speed = m_Settings.MoveSpeed * distanceScale * (input.Fast ? m_Settings.BoostMultiplier : 1.0f);
				m_Focus += glm::normalize(direction) * speed * std::max(deltaTime, 0.0f);
			}
		}
		else if (input.Pan) {
			const float scale = m_Distance * k_PanPerPixel * m_Settings.PanSensitivity;
			m_Focus += (-right * input.MouseDelta.x + up * input.MouseDelta.y) * scale;
		}

		if (input.Scroll != 0.0f) {
			m_Distance = std::clamp(m_Distance * std::pow(0.88f, input.Scroll * m_Settings.ZoomSensitivity), k_MinDistance, k_MaxDistance);
		}
	}

	EditorCamera3DNavigationMode EditorCamera3D::ResolveNavigationMode(const Input& input) const {
		if (m_Settings.NavigationMode != EditorCamera3DNavigationMode::Auto) return m_Settings.NavigationMode;
		return input.SelectionPivot ? EditorCamera3DNavigationMode::Orbit : EditorCamera3DNavigationMode::Fly;
	}

	void EditorCamera3D::Focus(const glm::vec3& target, float radius) {
		m_Focus = target;
		const float halfFov = glm::radians(m_Settings.FieldOfView * 0.5f);
		m_Distance = std::clamp(std::max(radius, 0.25f) / std::sin(halfFov) * 1.2f, k_MinDistance, k_MaxDistance);
	}

	glm::mat4 EditorCamera3D::GetWorldMatrix() const {
		const glm::quat orientation = Orientation(m_YawDegrees, m_PitchDegrees);
		glm::mat4 world = glm::mat4_cast(orientation);
		world[3] = glm::vec4(GetPosition(), 1.0f);
		return world;
	}

	glm::vec3 EditorCamera3D::GetPosition() const {
		return m_Focus + Orientation(m_YawDegrees, m_PitchDegrees) * glm::vec3(0.0f, 0.0f, m_Distance);
	}

	Camera3DView EditorCamera3D::GetView(float aspect) const {
		Camera3DView view;
		const glm::mat4 world = GetWorldMatrix();
		view.View = glm::inverse(world);
		// Near plane follows the zoom so close-ups don't clip and wide shots keep depth precision.
		const float nearClip = std::clamp(m_Distance * 0.01f, 0.01f, 1.0f);
		view.Projection = glm::perspectiveRH_ZO(glm::radians(m_Settings.FieldOfView), aspect > 0.0f ? aspect : 1.0f, nearClip, nearClip * 100000.0f);
		view.Position = glm::vec3(world[3]);
		return view;
	}

}
