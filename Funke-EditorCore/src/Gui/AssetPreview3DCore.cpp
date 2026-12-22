#include "Gui/AssetPreview3D.hpp"
#include "Assets/AssetLoader.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/RenderApi.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Path.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Funke {
	AssetPreview3D::AssetPreview3D() = default;
	AssetPreview3D::~AssetPreview3D() { Close(); }

	void AssetPreview3D::Open(const std::string& path) {
		if (path == m_Path && m_Error.empty()) {
			m_FocusPending = m_FramePending = true;
			return;
		}
		Close();
		m_Path = path;
		m_FocusPending = m_FramePending = true;
		m_Camera = EditorCamera3D{};
		m_Asset = AssetRegistry::GetGUID(path);
		m_IsMaterial = AssetRegistry::GetKind(m_Asset) == AssetKind::Material;
		m_Radius = m_IsMaterial ? 0.5f : 1.0f;
		AssetLoader::RetainAsset(m_Asset);
		Application* app = Application::GetInstance();
		if (!app || !app->GetRenderer3D()) {
			m_Error = "Enable the Funke.3D module to preview models and materials.";
			return;
		}
		if (!m_IsMaterial) {
			m_Load = AssetLoader::LoadAsync(m_Asset);
			if (!m_Load) m_Error = "Could not load this model.";
		}
	}

	void AssetPreview3D::Close() {
		if (m_Load) AssetLoader::Release(std::exchange(m_Load, 0));
		if (m_Asset) AssetLoader::ReleaseAsset(std::exchange(m_Asset, 0));
		m_Scene.reset();
		m_Target.Destroy();
		m_Path.clear();
		m_Error.clear();
		m_Revision = 0;
		m_Entity = entt::null;
		m_IsMaterial = false;
		m_Focused = m_Look = m_Pan = m_FramePending = m_FocusPending = false;
	}

	void AssetPreview3D::EnsureScene() {
		if (m_Scene) return;
		m_Scene = Scene::CreateDetachedScene("##AssetPreview3DView");
		m_Entity = m_Scene->CreateEntityHandle();
		auto& registry = m_Scene->GetRegistry();
		registry.emplace<Transform3DComponent>(m_Entity);
		auto& mesh = registry.emplace<MeshRendererComponent>(m_Entity);
		mesh.Mesh = PrimitiveMeshType::Sphere;
		mesh.Material = m_IsMaterial ? m_Asset : 0;
		mesh.CustomMesh = m_IsMaterial ? 0 : m_Asset;
		mesh.CastShadows = false;
		auto light = [&](Vec3 rotation, Color color, float intensity) {
			const auto entity = m_Scene->CreateEntityHandle();
			registry.emplace<Transform3DComponent>(entity).Rotation = rotation;
			auto& component = registry.emplace<DirectionalLightComponent>(entity);
			component.Color = color;
			component.Intensity = intensity;
			component.Ambient = Color{ 0.0f, 0.0f, 0.0f, 1.0f };
			component.CastShadows = false;
		};
		light(Vec3{ -35.0f, -35.0f, 0.0f }, Color{ 1.0f, 0.95f, 0.88f, 1.0f }, 3.0f);
		light(Vec3{ 15.0f, 65.0f, 0.0f }, Color{ 0.75f, 0.85f, 1.0f, 1.0f }, 1.2f);
		Transform3DHierarchySystem::Propagate(*m_Scene);
	}

	bool AssetPreview3D::UpdateModel(const MeshAsset& asset) {
		const glm::dvec3 minimum(asset.BoundsMin), maximum(asset.BoundsMax);
		const glm::dvec3 size = maximum - minimum;
		for (int axis = 0; axis < 3; ++axis) {
			if (!std::isfinite(minimum[axis]) || !std::isfinite(maximum[axis]) || size[axis] < 0.0) return false;
		}
		const double extent = std::max({ size.x, size.y, size.z });
		if (extent <= 0.0 || !std::isfinite(static_cast<float>(1.0 / extent))) return false;
		EnsureScene();
		auto& transform = m_Scene->GetRegistry().get<Transform3DComponent>(m_Entity);
		transform.Scale = Vec3(static_cast<float>(1.0 / extent));
		transform.Position = glm::vec3(-(minimum + size * 0.5) / extent);
		m_Radius = static_cast<float>(glm::length(size / extent) * 0.5);
		m_Revision = asset.Revision;
		Transform3DHierarchySystem::Propagate(*m_Scene);
		return true;
	}

	void AssetPreview3D::Frame(float aspect) {
		m_Camera.Focus(glm::vec3(0.0f), m_Radius / std::min(aspect, 1.0f));
		m_FramePending = false;
	}

	bool AssetPreview3D::RenderTarget(float width, float height, EditorCamera3DSettings settings, Color clear, const ViewStyle* style) {
		Application* app = Application::GetInstance();
		Renderer3D* renderer = app ? app->GetRenderer3D() : nullptr;
		if (!renderer || !m_Target.Recreate(static_cast<int>(width), static_cast<int>(height))) return false;
		settings.NavigationMode = EditorCamera3DNavigationMode::Orbit;
		m_Camera.SetSettings(settings);
		const float aspect = width / height;
		if (m_FramePending) Frame(aspect);
		Camera3DView view = m_Camera.GetView(aspect);
		view.Environment.Background = CameraBackground::Skybox;
		view.Environment.SkyTop = Color{ 0.85f, 0.88f, 0.95f, 1.0f };
		view.Environment.SkyHorizon = Color{ 0.65f, 0.65f, 0.65f, 1.0f };
		view.Environment.SkyGround = Color{ 0.12f, 0.13f, 0.16f, 1.0f };
		view.Environment.SkyAmbient = 0.8f;
		const RenderViewOptions previousOptions = renderer->GetViewOptions();
		const PolygonMode previousMode = RenderApi::GetPolygonMode();
		const Color previousClear = RenderApi::GetClearColor();
		RenderViewOptions options = style ? style->Options : RenderViewOptions{};
		options.Shadows = options.Fog = false;
		renderer->SetViewOptions(options);
		RenderApi::SetPolygonMode(PolygonMode::Filled);
		RenderApi::BindFramebuffer(m_Target);
		RenderApi::SetViewport(0, 0, static_cast<int>(width), static_cast<int>(height));
		RenderApi::SetClearColor(clear);
		RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
		const auto mode = style ? style->Mode : CameraTextures::DrawMode::Default;
		if (mode != CameraTextures::DrawMode::Triangle) renderer->RenderScene(*m_Scene, view);
		if (mode != CameraTextures::DrawMode::Default) {
			RenderApi::SetPolygonMode(PolygonMode::Wireframe);
			renderer->RenderScene(*m_Scene, view);
			RenderApi::SetPolygonMode(PolygonMode::Filled);
		}
		if (style && style->Grid) {
			const auto focus = m_Camera.GetFocus();
			renderer->DrawGrid({ focus.x, 0, focus.z }, 100, .1f, Color(.55f, .55f, .60f, .35f));
			renderer->FlushLines(view, true);
		}
		RenderApi::BindDefaultFramebuffer();
		if (Window* window = Application::GetWindow()) RenderApi::SetViewport(0, 0, window->GetWidth(), window->GetHeight());
		RenderApi::SetPolygonMode(previousMode);
		RenderApi::SetClearColor(previousClear);
		renderer->SetViewOptions(previousOptions);

		return true;
	}

	std::string AssetPreview3D::Prepare() {
		if (m_Load) {
			const auto result = AssetLoader::GetResult(m_Load);
			if (result.Status != AssetLoadStatus::Pending) {
				AssetLoader::Release(std::exchange(m_Load, 0));
				if (!result.Succeeded()) m_Error = result.Message.empty() ? "Could not load this model." : result.Message;
			}
		}
		if (m_Load) return "Loading model...";
		if (!m_Error.empty()) return m_Error;
		if (m_IsMaterial) {
			const Material* material = MaterialLibrary::Get(m_Asset);
			if (!material) return "Could not load this material.";
			else {
				const ShaderDescription* shader = material->Shader ? CustomShaderLibrary::GetDescription(material->Shader) : nullptr;
				if (shader && shader->Target != ShaderTarget::Mesh3D)
					return "Sphere previews require a Standard or Mesh3D material.";
				else EnsureScene();
			}
		}
		else {
			const MeshAsset* asset = MeshLibrary::Get(m_Asset);
			if (!asset || ((m_Revision != asset->Revision || !m_Scene) && !UpdateModel(*asset)))
				return "This model has no renderable geometry.";
		}
		return {};
	}
}
