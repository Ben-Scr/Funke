#include "pch.hpp"
#include "Scripting/ScriptBindingModuleSlots.hpp"
#include "Scripting/ManagedStringBuffer.hpp"
#include "Scripting/ScriptBindingGuard.hpp"
#include "Scripting/ScriptGlue.hpp"

#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/CameraFollowRigComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Collections/Viewport.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/Scene.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// C# bindings for the 3D components. Split from ScriptBindings.cpp so 3D additions don't recompile that TU.
namespace Funke {
	bool ResolveEntityReference(uint64_t entityID, Scene*& outScene, EntityHandle& outHandle);
	uint64_t GetEntityScriptId(const Scene& scene, EntityHandle handle);
	Scene* GetScene();

	namespace {
		template <typename TComponent>
		TComponent* Resolve(uint64_t entityID) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(entityID, scene, handle) || !scene->IsValid(handle)) {
				return nullptr;
			}
			return scene->GetRegistry().try_get<TComponent>(handle);
		}

		void WriteVec3(const Vec3& value, float* x, float* y, float* z) {
			*x = value.x; *y = value.y; *z = value.z;
		}

		void WriteColor(const Color& value, float* r, float* g, float* b, float* a) {
			*r = value.r; *g = value.g; *b = value.b; *a = value.a;
		}

		// Packed arrays: callers pass their own count; only the overlapping prefix is read or written.
		struct PackedWriter {
			float* Values;
			int Count;
			int Index = 0;
			void Put(float value) { if (Values && Index < Count) Values[Index] = value; ++Index; }
			void Put(const Color& c) { Put(c.r); Put(c.g); Put(c.b); Put(c.a); }
		};

		struct PackedReader {
			const float* Values;
			int Count;
			int Index = 0;
			float Get(float fallback) { const float v = (Values && Index < Count) ? Values[Index] : fallback; ++Index; return v; }
			Color Get(const Color& fallback) {
				const float r = Get(fallback.r), g = Get(fallback.g), b = Get(fallback.b), a = Get(fallback.a);
				return Color(r, g, b, a);
			}
		};

		// ── Transform3D ─────────────────────────────────────────────────

		void Funke_Transform3D_GetPosition(uint64_t id, float* x, float* y, float* z) {
			const auto* c = Resolve<Transform3DComponent>(id);
			WriteVec3(c ? c->Position : Vec3(0.0f), x, y, z);
		}
		void Funke_Transform3D_SetPosition(uint64_t id, float x, float y, float z) {
			if (auto* c = Resolve<Transform3DComponent>(id)) c->Position = { x, y, z };
		}
		void Funke_Transform3D_GetRotation(uint64_t id, float* x, float* y, float* z) {
			const auto* c = Resolve<Transform3DComponent>(id);
			WriteVec3(c ? c->Rotation : Vec3(0.0f), x, y, z);
		}
		void Funke_Transform3D_SetRotation(uint64_t id, float x, float y, float z) {
			if (auto* c = Resolve<Transform3DComponent>(id)) c->Rotation = { x, y, z };
		}
		void Funke_Transform3D_GetScale(uint64_t id, float* x, float* y, float* z) {
			const auto* c = Resolve<Transform3DComponent>(id);
			WriteVec3(c ? c->Scale : Vec3(1.0f), x, y, z);
		}
		void Funke_Transform3D_SetScale(uint64_t id, float x, float y, float z) {
			if (auto* c = Resolve<Transform3DComponent>(id)) c->Scale = { x, y, z };
		}
		// Not Transform3DComponent::WorldMatrix: that is the last Propagate's cache, so an entity spawned since then
		// (its OnStart) would read as if it had no parent, and moves made since would be missing.
		std::optional<glm::dmat4> CurrentWorldMatrix(uint64_t id) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(id, scene, handle) || !scene->GetRegistry().all_of<Transform3DComponent>(handle)) return std::nullopt;
			return Transform3DHierarchySystem::ComputeWorldMatrixPrecise(scene->GetRegistry(), handle);
		}

		void Funke_Transform3D_GetWorldPosition(uint64_t id, float* x, float* y, float* z) {
			const auto world = CurrentWorldMatrix(id);
			WriteVec3(world ? Vec3((*world)[3]) : Vec3(0.0f), x, y, z);
		}
		void Funke_Transform3D_GetRight(uint64_t id, float* x, float* y, float* z) {
			const auto world = CurrentWorldMatrix(id);
			WriteVec3(world ? Vec3(glm::normalize(glm::dvec3((*world)[0]))) : Vec3(1.0f, 0.0f, 0.0f), x, y, z);
		}
		void Funke_Transform3D_GetUp(uint64_t id, float* x, float* y, float* z) {
			const auto world = CurrentWorldMatrix(id);
			WriteVec3(world ? Vec3(glm::normalize(glm::dvec3((*world)[1]))) : Vec3(0.0f, 1.0f, 0.0f), x, y, z);
		}
		void Funke_Transform3D_GetForward(uint64_t id, float* x, float* y, float* z) {
			const auto world = CurrentWorldMatrix(id);
			WriteVec3(world ? Vec3(-glm::normalize(glm::dvec3((*world)[2]))) : Vec3(0.0f, 0.0f, -1.0f), x, y, z);
		}

		uint64_t Funke_CameraFollowRig_GetTarget(uint64_t id) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(id, scene, handle)) return 0;
			const auto* rig = scene->GetRegistry().try_get<CameraFollowRigComponent>(handle);
			return rig && scene->IsValid(rig->Target) ? GetEntityScriptId(*scene, rig->Target) : 0;
		}

		int Funke_CameraFollowRig_SetTarget(uint64_t id, uint64_t target) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(id, scene, handle)) return 0;
			auto* rig = scene->GetRegistry().try_get<CameraFollowRigComponent>(handle);
			if (!rig) return 0;
			Scene* other = nullptr;
			EntityHandle next = entt::null;
			if (target && (!ResolveEntityReference(target, other, next) || other != scene || next == handle || !scene->IsValid(next))) return 0;
			if (next != rig->Target) rig->Initialized = false;
			rig->Target = next;
			return 1;
		}

		void Funke_CameraFollowRig_GetOffset(uint64_t id, float* x, float* y, float* z) {
			const auto* rig = Resolve<CameraFollowRigComponent>(id);
			WriteVec3(rig ? rig->Offset : Vec3(0.0f), x, y, z);
		}

		void Funke_CameraFollowRig_SetOffset(uint64_t id, float x, float y, float z) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->Offset = Vec3(x, y, z);
		}

		float Funke_CameraFollowRig_GetDamping(uint64_t id) {
			const auto* rig = Resolve<CameraFollowRigComponent>(id);
			return rig ? rig->Damping : 0.0f;
		}

		void Funke_CameraFollowRig_SetDamping(uint64_t id, float value) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->Damping = value;
		}

		int Funke_CameraFollowRig_GetOrbit(uint64_t id) {
			const auto* rig = Resolve<CameraFollowRigComponent>(id);
			return rig ? rig->Orbit : false;
		}

		void Funke_CameraFollowRig_SetOrbit(uint64_t id, int value) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->Orbit = value != 0;
		}

		float Funke_CameraFollowRig_GetYaw(uint64_t id) {
			const auto* rig = Resolve<CameraFollowRigComponent>(id);
			return rig ? rig->Yaw : 0.0f;
		}

		void Funke_CameraFollowRig_SetYaw(uint64_t id, float value) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->Yaw = value;
		}

		float Funke_CameraFollowRig_GetPitch(uint64_t id) {
			const auto* rig = Resolve<CameraFollowRigComponent>(id);
			return rig ? rig->Pitch : 0.0f;
		}

		void Funke_CameraFollowRig_SetPitch(uint64_t id, float value) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->Pitch = value;
		}

		float Funke_CameraFollowRig_GetDistance(uint64_t id) {
			const auto* rig = Resolve<CameraFollowRigComponent>(id);
			return rig ? rig->Distance : 0.0f;
		}

		void Funke_CameraFollowRig_SetDistance(uint64_t id, float value) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->Distance = value;
		}

		int Funke_CameraFollowRig_GetLookAtTarget(uint64_t id) {
			const auto* rig = Resolve<CameraFollowRigComponent>(id);
			return rig ? rig->LookAtTarget : false;
		}

		void Funke_CameraFollowRig_SetLookAtTarget(uint64_t id, int value) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->LookAtTarget = value != 0;
		}

		void Funke_CameraFollowRig_Reset(uint64_t id) {
			if (auto* rig = Resolve<CameraFollowRigComponent>(id)) rig->Initialized = false;
		}

		// ── Camera3D ────────────────────────────────────────────────────

		int Funke_Camera3D_GetPostProcessingEnabled(uint64_t id) {
			const auto* c = Resolve<Camera3DComponent>(id);
			return c && c->PostProcessingEnabled ? 1 : 0;
		}

		void Funke_Camera3D_SetPostProcessingEnabled(uint64_t id, int enabled) {
			if (auto* c = Resolve<Camera3DComponent>(id)) c->PostProcessingEnabled = enabled != 0;
		}

		int Funke_Camera3D_GetProjection(uint64_t id) {
			const auto* c = Resolve<Camera3DComponent>(id);
			return c ? static_cast<int>(c->Projection) : 0;
		}
		void Funke_Camera3D_SetProjection(uint64_t id, int projection) {
			if (projection < 0 || projection > static_cast<int>(CameraProjection::Orthographic)) return;
			if (auto* c = Resolve<Camera3DComponent>(id)) c->Projection = static_cast<CameraProjection>(projection);
		}
		float Funke_Camera3D_GetFieldOfView(uint64_t id) {
			const auto* c = Resolve<Camera3DComponent>(id);
			return c ? c->FieldOfView : 60.0f;
		}
		void Funke_Camera3D_SetFieldOfView(uint64_t id, float degrees) {
			if (auto* c = Resolve<Camera3DComponent>(id)) c->FieldOfView = degrees;
		}
		float Funke_Camera3D_GetOrthographicSize(uint64_t id) {
			const auto* c = Resolve<Camera3DComponent>(id);
			return c ? c->OrthographicSize : 5.0f;
		}
		void Funke_Camera3D_SetOrthographicSize(uint64_t id, float size) {
			if (auto* c = Resolve<Camera3DComponent>(id)) c->OrthographicSize = size;
		}
		float Funke_Camera3D_GetNearClip(uint64_t id) {
			const auto* c = Resolve<Camera3DComponent>(id);
			return c ? c->NearClip : 0.1f;
		}
		void Funke_Camera3D_SetNearClip(uint64_t id, float value) {
			if (auto* c = Resolve<Camera3DComponent>(id)) c->NearClip = value;
		}
		float Funke_Camera3D_GetFarClip(uint64_t id) {
			const auto* c = Resolve<Camera3DComponent>(id);
			return c ? c->FarClip : 1000.0f;
		}
		void Funke_Camera3D_SetFarClip(uint64_t id, float value) {
			if (auto* c = Resolve<Camera3DComponent>(id)) c->FarClip = value;
		}
		void Funke_Camera3D_GetClearColor(uint64_t id, float* r, float* g, float* b, float* a) {
			const auto* c = Resolve<Camera3DComponent>(id);
			WriteColor(c ? c->ClearColor : Camera3DComponent{}.ClearColor, r, g, b, a);
		}
		void Funke_Camera3D_SetClearColor(uint64_t id, float r, float g, float b, float a) {
			if (auto* c = Resolve<Camera3DComponent>(id)) c->ClearColor = Color(r, g, b, a);
		}
		uint64_t Funke_Camera3D_GetMainEntity() {
			Scene* scene = GetScene();
			if (!scene) return 0;
			const EntityHandle handle = Camera3DComponent::FindMain(*scene);
			return handle == entt::null ? 0 : GetEntityScriptId(*scene, handle);
		}

		// ── MeshRenderer ────────────────────────────────────────────────

		int Funke_MeshRenderer_GetMesh(uint64_t id) {
			const auto* c = Resolve<MeshRendererComponent>(id);
			return c ? static_cast<int>(c->Mesh) : 0;
		}
		void Funke_MeshRenderer_SetMesh(uint64_t id, int mesh) {
			if (mesh < 0 || mesh >= static_cast<int>(k_PrimitiveMeshTypeCount)) return;
			if (auto* c = Resolve<MeshRendererComponent>(id)) c->Mesh = static_cast<PrimitiveMeshType>(mesh);
		}
		void Funke_MeshRenderer_GetColor(uint64_t id, float* r, float* g, float* b, float* a) {
			const auto* c = Resolve<MeshRendererComponent>(id);
			WriteColor(c ? c->Color : Color(), r, g, b, a);
		}
		void Funke_MeshRenderer_SetColor(uint64_t id, float r, float g, float b, float a) {
			if (auto* c = Resolve<MeshRendererComponent>(id)) c->Color = Color(r, g, b, a);
		}
		int Funke_MeshRenderer_GetLit(uint64_t id) {
			const auto* c = Resolve<MeshRendererComponent>(id);
			return c && c->Lit ? 1 : 0;
		}
		void Funke_MeshRenderer_SetLit(uint64_t id, int lit) {
			if (auto* c = Resolve<MeshRendererComponent>(id)) c->Lit = lit != 0;
		}

		// ── DirectionalLight ────────────────────────────────────────────

		void Funke_DirectionalLight_GetColor(uint64_t id, float* r, float* g, float* b, float* a) {
			const auto* c = Resolve<DirectionalLightComponent>(id);
			WriteColor(c ? c->Color : Color(), r, g, b, a);
		}
		void Funke_DirectionalLight_SetColor(uint64_t id, float r, float g, float b, float a) {
			if (auto* c = Resolve<DirectionalLightComponent>(id)) c->Color = Color(r, g, b, a);
		}
		float Funke_DirectionalLight_GetIntensity(uint64_t id) {
			const auto* c = Resolve<DirectionalLightComponent>(id);
			return c ? c->Intensity : 1.0f;
		}
		void Funke_DirectionalLight_SetIntensity(uint64_t id, float intensity) {
			if (auto* c = Resolve<DirectionalLightComponent>(id)) c->Intensity = intensity;
		}
		void Funke_DirectionalLight_GetAmbient(uint64_t id, float* r, float* g, float* b, float* a) {
			const auto* c = Resolve<DirectionalLightComponent>(id);
			WriteColor(c ? c->Ambient : DirectionalLightComponent{}.Ambient, r, g, b, a);
		}
		void Funke_DirectionalLight_SetAmbient(uint64_t id, float r, float g, float b, float a) {
			if (auto* c = Resolve<DirectionalLightComponent>(id)) c->Ambient = Color(r, g, b, a);
		}
		int Funke_DirectionalLight_GetCastShadows(uint64_t id) {
			const auto* c = Resolve<DirectionalLightComponent>(id);
			return c && c->CastShadows ? 1 : 0;
		}
		void Funke_DirectionalLight_SetCastShadows(uint64_t id, int castShadows) {
			if (auto* c = Resolve<DirectionalLightComponent>(id)) c->CastShadows = castShadows != 0;
		}
		float Funke_DirectionalLight_GetAngularSize(uint64_t id) {
			const auto* c = Resolve<DirectionalLightComponent>(id);
			return c ? c->AngularSize : 0.0f;
		}
		void Funke_DirectionalLight_SetAngularSize(uint64_t id, float degrees) {
			auto* c = Resolve<DirectionalLightComponent>(id);
			if (c && std::isfinite(degrees)) c->AngularSize = std::clamp(degrees, 0.0f, 20.0f);
		}

		// ── MeshRenderer material / shadows ─────────────────────────────

		uint64_t Funke_MeshRenderer_GetMaterial(uint64_t id) {
			const auto* c = Resolve<MeshRendererComponent>(id);
			return c ? c->Material : 0;
		}
		void Funke_MeshRenderer_SetMaterial(uint64_t id, uint64_t materialGuid) {
			if (auto* c = Resolve<MeshRendererComponent>(id)) c->Material = materialGuid;
		}
		int Funke_MeshRenderer_GetCastShadows(uint64_t id) {
			const auto* c = Resolve<MeshRendererComponent>(id);
			return c && c->CastShadows ? 1 : 0;
		}
		void Funke_MeshRenderer_SetCastShadows(uint64_t id, int castShadows) {
			if (auto* c = Resolve<MeshRendererComponent>(id)) c->CastShadows = castShadows != 0;
		}

		uint64_t Funke_MeshRenderer_GetCustomMesh(uint64_t id) {
			const auto* c = Resolve<MeshRendererComponent>(id);
			return c ? c->CustomMesh : 0;
		}
		void Funke_MeshRenderer_SetCustomMesh(uint64_t id, uint64_t meshGuid) {
			if (auto* c = Resolve<MeshRendererComponent>(id)) {
				if (c->CustomMesh != meshGuid) c->MaterialOverrides = {};
				c->CustomMesh = meshGuid;
			}
		}

		// ── Mesh asset (read-only) ──────────────────────────────────────
		// Layout: vertexCount, triangleCount, boundsMin xyz, boundsMax xyz (8). Returns 0 when the asset can't be loaded.

		int Funke_Mesh_GetInfo(uint64_t guid, float* values, int count) {
			const MeshAsset* asset = MeshLibrary::Get(guid);
			PackedWriter out{ values, count };
			out.Put(asset ? static_cast<float>(asset->Data.Vertices.size()) : 0.0f);
			out.Put(asset ? static_cast<float>(asset->Data.Indices.size() / 3) : 0.0f);
			const glm::vec3 minPoint = asset ? asset->BoundsMin : glm::vec3(0.0f);
			const glm::vec3 maxPoint = asset ? asset->BoundsMax : glm::vec3(0.0f);
			out.Put(minPoint.x); out.Put(minPoint.y); out.Put(minPoint.z);
			out.Put(maxPoint.x); out.Put(maxPoint.y); out.Put(maxPoint.z);
			return asset ? 1 : 0;
		}

		// ── Runtime mesh ─────────────────────────────────────────────────

		uint64_t Funke_Mesh_CreateRuntime() {
			return MeshLibrary::CreateRuntime();
		}

		int Funke_Mesh_SetData(uint64_t guid, const float* positions, const float* normals, const float* uvs, int vertexCount,
			const uint32_t* indices, int indexCount) {
			if (vertexCount < 0 || indexCount < 0) return 0;
			return MeshLibrary::WriteRuntimeData(guid, positions, normals, uvs, static_cast<size_t>(vertexCount), indices,
				static_cast<size_t>(indexCount)) ? 1 : 0;
		}

		int Funke_Mesh_DestroyRuntime(uint64_t guid) {
			return MeshLibrary::DestroyRuntime(guid) ? 1 : 0;
		}

		int Funke_Mesh_IsRuntime(uint64_t guid) {
			return MeshLibrary::IsLiveRuntime(guid) ? 1 : 0;
		}

		int Funke_Mesh_GetData(uint64_t guid, float* positions, float* normals, float* uvs, int vertexCapacity,
			uint32_t* indices, int indexCapacity) {
			const MeshAsset* asset = MeshLibrary::Get(guid);
			if (!asset) return 0;
			const auto& vertices = asset->Data.Vertices;
			const size_t vertexCount = std::min(vertices.size(), static_cast<size_t>(std::max(vertexCapacity, 0)));
			for (size_t i = 0; i < vertexCount; ++i) {
				const MeshVertex& v = vertices[i];
				if (positions) std::memcpy(positions + i * 3, v.Position, sizeof(v.Position));
				if (normals) std::memcpy(normals + i * 3, v.Normal, sizeof(v.Normal));
				if (uvs) std::memcpy(uvs + i * 2, v.UV, sizeof(v.UV));
			}
			if (indices) {
				const size_t indexCount = std::min(asset->Data.Indices.size(), static_cast<size_t>(std::max(indexCapacity, 0)));
				std::memcpy(indices, asset->Data.Indices.data(), indexCount * sizeof(uint32_t));
			}
			return 1;
		}

		uint64_t Funke_Mesh_CreateRuntimeCopy(uint64_t sourceGuid) {
			const MeshAsset* source = MeshLibrary::Get(sourceGuid);
			if (!source) return 0;
			// Copy before CreateRuntime: storing a new mesh may move the library entry `source` points into.
			PrimitiveMeshData data = source->Data;
			const uint64_t guid = MeshLibrary::CreateRuntime();
			if (guid != 0 && !MeshLibrary::SetRuntimeData(guid, std::move(data))) {
				MeshLibrary::DestroyRuntime(guid);
				return 0;
			}
			return guid;
		}

		// ── Material (live shared instance; files are not written) ──────
		// Layout: baseColor rgba, metallic, roughness, emissive rgb, emissiveIntensity, lit, tiling xy, offset xy, surface (16).

		int Funke_Material_Get(uint64_t guid, float* values, int count) {
			const Material* material = MaterialLibrary::Get(guid);
			const Material m = material ? *material : Material{};
			PackedWriter out{ values, count };
			out.Put(m.BaseColor);
			out.Put(m.Metallic);
			out.Put(m.Roughness);
			out.Put(m.EmissiveColor.r); out.Put(m.EmissiveColor.g); out.Put(m.EmissiveColor.b);
			out.Put(m.EmissiveIntensity);
			out.Put(m.Lit ? 1.0f : 0.0f);
			out.Put(m.Tiling.x); out.Put(m.Tiling.y);
			out.Put(m.Offset.x); out.Put(m.Offset.y);
			out.Put(static_cast<float>(m.Surface));
			return material ? 1 : 0;
		}
		void Funke_Material_Set(uint64_t guid, const float* values, int count) {
			const Material* current = MaterialLibrary::Get(guid);
			if (!current) return;
			Material m = *current;
			PackedReader in{ values, count };
			m.BaseColor = in.Get(m.BaseColor);
			m.Metallic = std::clamp(in.Get(m.Metallic), 0.0f, 1.0f);
			m.Roughness = std::clamp(in.Get(m.Roughness), 0.0f, 1.0f);
			const float er = in.Get(m.EmissiveColor.r), eg = in.Get(m.EmissiveColor.g), eb = in.Get(m.EmissiveColor.b);
			m.EmissiveColor = Color(er, eg, eb, 1.0f);
			m.EmissiveIntensity = std::max(in.Get(m.EmissiveIntensity), 0.0f);
			m.Lit = in.Get(m.Lit ? 1.0f : 0.0f) > 0.5f;
			m.Tiling.x = in.Get(m.Tiling.x); m.Tiling.y = in.Get(m.Tiling.y);
			m.Offset.x = in.Get(m.Offset.x); m.Offset.y = in.Get(m.Offset.y);
			const int surface = static_cast<int>(in.Get(static_cast<float>(m.Surface)) + 0.5f);
			if (surface >= 0 && surface < k_MaterialSurfaceCount) m.Surface = static_cast<MaterialSurface>(surface);
			MaterialLibrary::Set(guid, m);
		}
		uint64_t Funke_Material_GetTexture(uint64_t guid) {
			const Material* material = MaterialLibrary::Get(guid);
			return material ? material->BaseColorTexture : 0;
		}
		void Funke_Material_SetTexture(uint64_t guid, uint64_t textureGuid) {
			const Material* current = MaterialLibrary::Get(guid);
			if (!current) return;
			Material m = *current;
			m.BaseColorTexture = textureGuid;
			MaterialLibrary::Set(guid, m);
		}

		// ── Point / Spot lights ─────────────────────────────────────────
		// Point: color rgba, intensity, range, castShadows, shadowBias, shadowNearPlane (9). Spot: color rgba, intensity,
		// range, innerAngle, outerAngle, castShadows, shadowBias, shadowNearPlane (11). Shorter arrays keep the rest.

		void Funke_PointLight_Get(uint64_t id, float* values, int count) {
			const auto* c = Resolve<PointLightComponent>(id);
			const PointLightComponent v = c ? *c : PointLightComponent{};
			PackedWriter out{ values, count };
			out.Put(v.Color); out.Put(v.Intensity); out.Put(v.Range);
			out.Put(v.CastShadows ? 1.0f : 0.0f); out.Put(v.ShadowBias); out.Put(v.ShadowNearPlane);
		}
		void Funke_PointLight_Set(uint64_t id, const float* values, int count) {
			auto* c = Resolve<PointLightComponent>(id);
			if (!c) return;
			PackedReader in{ values, count };
			c->Color = in.Get(c->Color);
			c->Intensity = std::max(in.Get(c->Intensity), 0.0f);
			c->Range = std::max(in.Get(c->Range), 0.0f);
			c->CastShadows = in.Get(c->CastShadows ? 1.0f : 0.0f) != 0.0f;
			c->ShadowBias = std::clamp(in.Get(c->ShadowBias), 0.0f, 10.0f);
			c->ShadowNearPlane = std::clamp(in.Get(c->ShadowNearPlane), 0.01f, 100.0f);
		}
		void Funke_SpotLight_Get(uint64_t id, float* values, int count) {
			const auto* c = Resolve<SpotLightComponent>(id);
			const SpotLightComponent v = c ? *c : SpotLightComponent{};
			PackedWriter out{ values, count };
			out.Put(v.Color); out.Put(v.Intensity); out.Put(v.Range); out.Put(v.InnerAngle); out.Put(v.OuterAngle);
			out.Put(v.CastShadows ? 1.0f : 0.0f); out.Put(v.ShadowBias); out.Put(v.ShadowNearPlane);
		}
		void Funke_SpotLight_Set(uint64_t id, const float* values, int count) {
			auto* c = Resolve<SpotLightComponent>(id);
			if (!c) return;
			PackedReader in{ values, count };
			c->Color = in.Get(c->Color);
			c->Intensity = std::max(in.Get(c->Intensity), 0.0f);
			c->Range = std::max(in.Get(c->Range), 0.0f);
			c->InnerAngle = std::clamp(in.Get(c->InnerAngle), 0.0f, 89.9f);
			c->OuterAngle = std::clamp(in.Get(c->OuterAngle), 0.1f, 89.9f);
			c->CastShadows = in.Get(c->CastShadows ? 1.0f : 0.0f) != 0.0f;
			c->ShadowBias = std::clamp(in.Get(c->ShadowBias), 0.0f, 10.0f);
			c->ShadowNearPlane = std::clamp(in.Get(c->ShadowNearPlane), 0.01f, 100.0f);
		}

		// ── Camera3D sky ────────────────────────────────────────────────
		// Layout: background, skyTop rgba, skyHorizon rgba, skyGround rgba, sunSize, skyAmbient, ambientFromSkybox (16),
		// fog, fogColor rgba, fogStart, fogEnd (23).

		void Funke_Camera3D_GetSky(uint64_t id, float* values, int count) {
			const auto* c = Resolve<Camera3DComponent>(id);
			const Camera3DComponent v = c ? *c : Camera3DComponent{};
			PackedWriter out{ values, count };
			out.Put(static_cast<float>(v.Background));
			out.Put(v.SkyTopColor); out.Put(v.SkyHorizonColor); out.Put(v.SkyGroundColor);
			out.Put(v.SunSize); out.Put(v.SkyAmbient);
			out.Put(v.AmbientFromSkybox ? 1.0f : 0.0f);
			out.Put(v.FogEnabled ? 1.0f : 0.0f);
			out.Put(v.FogColor);
			out.Put(v.FogStart); out.Put(v.FogEnd);
		}
		void Funke_Camera3D_SetSky(uint64_t id, const float* values, int count) {
			auto* c = Resolve<Camera3DComponent>(id);
			if (!c) return;
			PackedReader in{ values, count };
			const int background = static_cast<int>(in.Get(static_cast<float>(c->Background)) + 0.5f);
			c->Background = background == static_cast<int>(CameraBackground::SolidColor) ? CameraBackground::SolidColor : CameraBackground::Skybox;
			c->SkyTopColor = in.Get(c->SkyTopColor);
			c->SkyHorizonColor = in.Get(c->SkyHorizonColor);
			c->SkyGroundColor = in.Get(c->SkyGroundColor);
			c->SunSize = std::clamp(in.Get(c->SunSize), 0.0f, 45.0f);
			c->SkyAmbient = std::max(in.Get(c->SkyAmbient), 0.0f);
			c->AmbientFromSkybox = in.Get(c->AmbientFromSkybox ? 1.0f : 0.0f) >= 0.5f;
			c->FogEnabled = in.Get(c->FogEnabled ? 1.0f : 0.0f) >= 0.5f;
			c->FogColor = in.Get(c->FogColor);
			c->FogStart = std::max(in.Get(c->FogStart), 0.0f);
			c->FogEnd = std::max(in.Get(c->FogEnd), 0.0f);
		}
		uint64_t Funke_Camera3D_GetSkyboxMaterial(uint64_t id) {
			const auto* c = Resolve<Camera3DComponent>(id);
			return c ? c->SkyboxMaterial : 0;
		}
		void Funke_Camera3D_SetSkyboxMaterial(uint64_t id, uint64_t materialGuid) {
			if (auto* c = Resolve<Camera3DComponent>(id)) c->SkyboxMaterial = materialGuid;
		}

		// The surface script screen points refer to (Input.MousePosition): the game view or aspect-locked region,
		// otherwise the main viewport.
		bool ScriptScreenSize(glm::vec2& size) {
			const Window::UIRegion region = Window::GetUIRegion();
			if (region.IsActive()) {
				size = { static_cast<float>(region.Width), static_cast<float>(region.Height) };
				return true;
			}
			const Viewport* viewport = Window::GetMainViewport();
			if (!viewport || viewport->GetWidth() <= 0 || viewport->GetHeight() <= 0) return false;
			size = { static_cast<float>(viewport->GetWidth()), static_cast<float>(viewport->GetHeight()) };
			return true;
		}

		bool ResolveCamera(uint64_t id, const Camera3DComponent*& camera, glm::mat4& world) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(id, scene, handle) || !scene->IsValid(handle) || !scene->HasComponent<Camera3DComponent>(handle)) {
				return false;
			}
			camera = &scene->GetComponent<Camera3DComponent>(handle);
			// Scripts may have moved the camera this frame; the hierarchy pass runs later.
			world = Transform3DHierarchySystem::ComputeWorldMatrix(scene->GetRegistry(), handle);
			return true;
		}

		int Funke_Camera3D_ScreenPointToRay(uint64_t id, float screenX, float screenY, float* values, int count) {
			if (!values || count < 6) return 0;
			const Camera3DComponent* camera = nullptr;
			glm::mat4 world(1.0f);
			glm::vec2 size(0.0f);
			if (!ResolveCamera(id, camera, world) || !ScriptScreenSize(size)) return 0;
			const Camera3DRay ray = Camera3DComponent::ScreenPointToRay(world, *camera, { screenX, screenY }, size);
			values[0] = ray.Origin.x; values[1] = ray.Origin.y; values[2] = ray.Origin.z;
			values[3] = ray.Direction.x; values[4] = ray.Direction.y; values[5] = ray.Direction.z;
			return 1;
		}

		int Funke_Camera3D_WorldToScreenPoint(uint64_t id, float x, float y, float z, float* values, int count) {
			if (!values || count < 3) return 0;
			const Camera3DComponent* camera = nullptr;
			glm::mat4 world(1.0f);
			glm::vec2 size(0.0f);
			if (!ResolveCamera(id, camera, world) || !ScriptScreenSize(size)) return 0;
			glm::vec3 screen(0.0f);
			const bool inFront = Camera3DComponent::WorldToScreenPoint(world, *camera, { x, y, z }, size, screen);
			values[0] = screen.x; values[1] = screen.y; values[2] = screen.z;
			return inFront ? 1 : 0;
		}
	}

	namespace {
		// ── ParticleSystem3D ────────────────────────────────────────────
		// Packed (the seven after softFadeDistance are renderMode, stretchSeconds, four 16-bit words of particleMesh, simulation): lifeTime, speed, size, emitOverTime, color rgba, useGravity, gravity xyz, maxParticles,
		// playOnAwake, blendMode, simulationSpace, shape, radius, coneAngle, drag, angularVelocity, lit, softFadeDistance.
		// From 30: collision, planePoint xyz, planeNormal xyz, bounce, friction, collisionRadius, dieOnCollision,
		// maxCollisionQueries, then four 16-bit words of the target entity and a count for birth, collision and death (57 in all).
		// Shorter arrays from older callers leave the trailing fields unchanged.
		// Control ops: 0 Play, 1 Pause, 2 Stop, 3 Restart, 4 Clear (stop and remove live particles).

		void Funke_ParticleSystem3D_Get(uint64_t id, float* values, int count) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			const bool found = ResolveEntityReference(id, scene, handle);
			const auto* c = found ? scene->GetRegistry().try_get<ParticleSystem3DComponent>(handle) : nullptr;
			const ParticleSystem3DComponent fallback;
			const ParticleSystem3DComponent& v = c ? *c : fallback;
			PackedWriter out{ values, count };
			out.Put(v.LifeTime); out.Put(v.Speed); out.Put(v.Size); out.Put(v.EmitOverTime); out.Put(v.Color);
			out.Put(v.UseGravity ? 1.0f : 0.0f); out.Put(v.Gravity.x); out.Put(v.Gravity.y); out.Put(v.Gravity.z);
			out.Put(static_cast<float>(v.MaxParticles)); out.Put(v.PlayOnAwake ? 1.0f : 0.0f);
			out.Put(static_cast<float>(v.BlendMode)); out.Put(static_cast<float>(v.SimulationSpace)); out.Put(static_cast<float>(v.Shape));
			out.Put(v.Radius); out.Put(v.ConeAngle); out.Put(v.Drag); out.Put(v.AngularVelocity);
			out.Put(v.Lit ? 1.0f : 0.0f); out.Put(v.SoftFadeDistance);
			out.Put(static_cast<float>(v.RenderMode)); out.Put(v.StretchSeconds);
			// Four exactly representable words preserve all 64 bits through the float binding.
			for (int i = 0; i < 4; ++i) out.Put(static_cast<float>((v.ParticleMesh >> (16 * i)) & 0xffff));
			out.Put(static_cast<float>(v.Simulation));
			out.Put(static_cast<float>(v.Collision));
			out.Put(v.PlanePoint.x); out.Put(v.PlanePoint.y); out.Put(v.PlanePoint.z);
			out.Put(v.PlaneNormal.x); out.Put(v.PlaneNormal.y); out.Put(v.PlaneNormal.z);
			out.Put(v.Bounce); out.Put(v.Friction); out.Put(v.CollisionRadius); out.Put(v.DieOnCollision ? 1.0f : 0.0f);
			out.Put(static_cast<float>(v.MaxCollisionQueries));
			for (const auto* sub : { &v.OnBirth, &v.OnCollision, &v.OnDeath }) {
				const uint64_t target = c && scene->IsValid(sub->Target) ? GetEntityScriptId(*scene, sub->Target) : 0;
				for (int i = 0; i < 4; ++i) out.Put(static_cast<float>((target >> (16 * i)) & 0xffff));
				out.Put(static_cast<float>(sub->Count));
			}
		}
		void Funke_ParticleSystem3D_Set(uint64_t id, const float* values, int count) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			auto* c = ResolveEntityReference(id, scene, handle) ? scene->GetRegistry().try_get<ParticleSystem3DComponent>(handle) : nullptr;
			if (!c) return;
			PackedReader in{ values, count };
			auto readEnum = [&in](auto current, int maxValue) {
				using TEnum = decltype(current);
				const int value = static_cast<int>(in.Get(static_cast<float>(current)));
				return (value < 0 || value > maxValue) ? current : static_cast<TEnum>(value);
			};
			c->LifeTime = std::max(in.Get(c->LifeTime), 0.001f);
			c->Speed = in.Get(c->Speed);
			c->Size = std::max(in.Get(c->Size), 0.0f);
			c->EmitOverTime = std::max(in.Get(c->EmitOverTime), 0.0f);
			c->Color = in.Get(c->Color);
			c->UseGravity = in.Get(c->UseGravity ? 1.0f : 0.0f) != 0.0f;
			c->Gravity.x = in.Get(c->Gravity.x);
			c->Gravity.y = in.Get(c->Gravity.y);
			c->Gravity.z = in.Get(c->Gravity.z);
			c->MaxParticles = static_cast<uint32_t>(std::clamp(in.Get(static_cast<float>(c->MaxParticles)), 1.0f, 1000000.0f));
			c->PlayOnAwake = in.Get(c->PlayOnAwake ? 1.0f : 0.0f) != 0.0f;
			c->BlendMode = readEnum(c->BlendMode, static_cast<int>(ParticleBlendMode3D::Additive));
			c->SimulationSpace = readEnum(c->SimulationSpace, static_cast<int>(ParticleSpace3D::World));
			c->Shape = readEnum(c->Shape, static_cast<int>(ParticleShape3D::Box));
			c->Radius = std::max(in.Get(c->Radius), 0.0f);
			c->ConeAngle = std::clamp(in.Get(c->ConeAngle), 0.0f, 89.9f);
			c->Drag = std::max(in.Get(c->Drag), 0.0f);
			c->AngularVelocity = in.Get(c->AngularVelocity);
			c->Lit = in.Get(c->Lit ? 1.0f : 0.0f) != 0.0f;
			c->SoftFadeDistance = std::max(in.Get(c->SoftFadeDistance), 0.0f);
			c->RenderMode = readEnum(c->RenderMode, static_cast<int>(ParticleRenderMode3D::Mesh));
			c->StretchSeconds = std::clamp(in.Get(c->StretchSeconds), 0.0f, 10.0f);
			if (count >= 29 && values) {
				uint64_t mesh = 0;
				for (int i = 0; i < 4; ++i) {
					const float word = in.Get(0.0f);
					if (!(word >= 0 && word <= 65535)) return;
					mesh |= static_cast<uint64_t>(word) << (16 * i);
				}
				c->ParticleMesh = mesh;
				c->Simulation = readEnum(c->Simulation, static_cast<int>(ParticleSimulation3D::Gpu));
			}
			if (count >= 57 && values) {
				c->Collision = readEnum(c->Collision, static_cast<int>(ParticleCollision3D::Physics));
				for (Vec3* vector : { &c->PlanePoint, &c->PlaneNormal })
					for (int i = 0; i < 3; ++i) (*vector)[i] = in.Get(0.0f);
				c->Bounce = std::clamp(in.Get(c->Bounce), 0.0f, 1.0f);
				c->Friction = std::clamp(in.Get(c->Friction), 0.0f, 1.0f);
				c->CollisionRadius = std::max(in.Get(c->CollisionRadius), 0.0f);
				c->DieOnCollision = in.Get(0.0f) != 0.0f;
				c->MaxCollisionQueries = static_cast<uint32_t>(std::clamp(in.Get(static_cast<float>(c->MaxCollisionQueries)), 1.0f, 2048.0f));
				for (auto* sub : { &c->OnBirth, &c->OnCollision, &c->OnDeath }) {
					uint64_t target = 0;
					for (int i = 0; i < 4; ++i) target |= static_cast<uint64_t>(std::clamp(in.Get(0.0f), 0.0f, 65535.0f)) << (16 * i);
					Scene* other = nullptr;
					EntityHandle next = entt::null;
					sub->Target = target && ResolveEntityReference(target, other, next) && other == scene ? next : EntityHandle(entt::null);
					sub->Count = static_cast<uint32_t>(std::clamp(in.Get(1.0f), 1.0f, 1000.0f));
				}
			}
		}
		void Funke_ParticleSystem3D_Control(uint64_t id, int op) {
			auto* c = Resolve<ParticleSystem3DComponent>(id);
			if (!c) return;
			switch (op) {
				case 0: c->Play(); break;
				case 1: c->Pause(); break;
				case 2: c->Stop(); break;
				case 3: c->Restart(); break;
				case 4: c->StopAndReset(); break;
				default: break;
			}
		}
		void Funke_ParticleSystem3D_Emit(uint64_t id, int count) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (count <= 0 || !ResolveEntityReference(id, scene, handle) || !scene->IsValid(handle)) return;
			auto* c = scene->GetRegistry().try_get<ParticleSystem3DComponent>(handle);
			if (!c) return;
			// A script that moved the emitter this frame expects the burst at the new pose, not the last Simulate's.
			c->SetEmitterWorld(Transform3DHierarchySystem::ComputeWorldMatrix(scene->GetRegistry(), handle));
			c->Emit(static_cast<size_t>(count));
		}
		// Bit 0 = emitting, bit 1 = simulating, bit 2 = simulated on the GPU (the count is then an upper bound).
		int Funke_ParticleSystem3D_GetState(uint64_t id, int* particleCount) {
			const auto* c = Resolve<ParticleSystem3DComponent>(id);
			if (particleCount) *particleCount = c ? static_cast<int>(c->GetParticleCount()) : 0;
			if (!c) return 0;
			return (c->IsEmitting() ? 1 : 0) | (c->IsSimulating() ? 2 : 0) | (c->RunsOnGpu() ? 4 : 0);
		}
		uint64_t Funke_ParticleSystem3D_GetTexture(uint64_t id) {
			const auto* c = Resolve<ParticleSystem3DComponent>(id);
			return c ? c->Texture : 0;
		}
		void Funke_ParticleSystem3D_SetTexture(uint64_t id, uint64_t textureGuid) {
			if (auto* c = Resolve<ParticleSystem3DComponent>(id)) c->Texture = textureGuid;
		}
		// ── SkinnedMeshRenderer ─────────────────────────────────────────

		// The selected axes, also while Root Motion is Off.
		int RootMotionAxisBits(const SkinnedMeshRendererComponent& c) {
			return (c.RootMotionXZ ? RootMotionAxis::XZ : 0) | (c.RootMotionY ? RootMotionAxis::Y : 0) | (c.RootMotionYaw ? RootMotionAxis::Yaw : 0);
		}

		const SkinnedMeshData* SkinOf(const SkinnedMeshRendererComponent& c) {
			const MeshAsset* asset = MeshLibrary::Get(c.Model);
			return asset ? asset->Skin.get() : nullptr;
		}

		// speed, loop, playOnAwake, time, playing, lit, castShadows, color rgba, cullingMode, distanceRate,
		// halfRateDistance, quarterRateDistance, rootMotion, rootMotionAxes (1 XZ | 2 Y | 4 yaw),
		// rootMotionDeltaPosition xyz, rootMotionDeltaYaw (degrees)
		void Funke_SkinnedMeshRenderer_Get(uint64_t id, float* values, int count) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshRendererComponent fallback;
			const SkinnedMeshRendererComponent& v = c ? *c : fallback;
			PackedWriter out{ values, count };
			out.Put(v.Speed); out.Put(v.Loop ? 1.0f : 0.0f); out.Put(v.PlayOnAwake ? 1.0f : 0.0f); out.Put(v.Time);
			out.Put(v.Playing ? 1.0f : 0.0f); out.Put(v.Lit ? 1.0f : 0.0f); out.Put(v.CastShadows ? 1.0f : 0.0f); out.Put(v.Color);
			out.Put(static_cast<float>(v.CullingMode)); out.Put(static_cast<float>(v.DistanceRate));
			out.Put(v.HalfRateDistance); out.Put(v.QuarterRateDistance);
			out.Put(static_cast<float>(v.RootMotion));
			out.Put(static_cast<float>(RootMotionAxisBits(v)));
			out.Put(v.RootMotionDeltaPosition.x); out.Put(v.RootMotionDeltaPosition.y); out.Put(v.RootMotionDeltaPosition.z);
			out.Put(glm::degrees(v.RootMotionDeltaYaw));
		}
		// Same layout; playing and the root motion delta are read-only.
		void Funke_SkinnedMeshRenderer_Set(uint64_t id, const float* values, int count) {
			auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			if (!c) return;
			PackedReader in{ values, count };
			c->Speed = in.Get(c->Speed);
			c->Loop = in.Get(c->Loop ? 1.0f : 0.0f) != 0.0f;
			c->PlayOnAwake = in.Get(c->PlayOnAwake ? 1.0f : 0.0f) != 0.0f;
			const float time = in.Get(c->Time);
			const SkinnedMeshData* data = SkinOf(*c);
			const int clip = data ? SkinnedMeshAnimationSystem::ResolveClip(*c, *data) : -1;
			c->Time = clip >= 0 ? std::clamp(time, 0.0f, data->Clips[static_cast<size_t>(clip)].Duration) : std::max(time, 0.0f);
			in.Get(0.0f);
			c->Lit = in.Get(c->Lit ? 1.0f : 0.0f) != 0.0f;
			c->CastShadows = in.Get(c->CastShadows ? 1.0f : 0.0f) != 0.0f;
			c->Color = in.Get(c->Color);
			c->CullingMode = static_cast<AnimationCullingMode>(std::clamp(static_cast<int>(in.Get(static_cast<float>(c->CullingMode))), 0, 2));
			c->DistanceRate = static_cast<AnimationDistanceRate>(std::clamp(static_cast<int>(in.Get(static_cast<float>(c->DistanceRate))), 0, 2));
			c->HalfRateDistance = std::max(in.Get(c->HalfRateDistance), 0.0f);
			c->QuarterRateDistance = std::max(in.Get(c->QuarterRateDistance), 0.0f);
			c->RootMotion = static_cast<RootMotionMode>(std::clamp(static_cast<int>(in.Get(static_cast<float>(c->RootMotion))), 0, 3));
			const int axes = static_cast<int>(in.Get(static_cast<float>(RootMotionAxisBits(*c))));
			c->RootMotionXZ = (axes & RootMotionAxis::XZ) != 0;
			c->RootMotionY = (axes & RootMotionAxis::Y) != 0;
			c->RootMotionYaw = (axes & RootMotionAxis::Yaw) != 0;
		}
		// which: 0 = model, 1 = material
		uint64_t Funke_SkinnedMeshRenderer_GetAsset(uint64_t id, int which) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			if (!c) return 0;
			return which == 0 ? c->Model : c->Material;
		}
		void Funke_SkinnedMeshRenderer_SetAsset(uint64_t id, int which, uint64_t guid) {
			auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			if (!c) return;
			if (which == 0) {
                if (c->Model != guid) c->MaterialOverrides = {};
                c->Model = guid;
            }
			else c->Material = guid;
		}
		void Funke_SkinnedMeshRenderer_Play(uint64_t id, const char* clip, float crossFade) {
			auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			if (!c) return;
			SkinnedMeshAnimationSystem::Play(*c, SkinOf(*c), clip ? std::string(clip) : std::string{}, std::max(crossFade, 0.0f));
		}
		// op: 0 = pause, 1 = resume, 2 = stop (back to the clip's start)
		void Funke_SkinnedMeshRenderer_Control(uint64_t id, int op) {
			auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			if (!c) return;
			c->Awoken = true;
			switch (op) {
				case 0: c->Playing = false; break;
				case 1: c->Playing = true; break;
				case 2:
					c->Playing = false;
					c->Time = 0.0f;
					c->PreviousClip = -1;
					c->Fade = 1.0f;
					break;
				default: break;
			}
		}
		// The clip that plays (the first one when Clip is empty); "" when the model has none.
		int Funke_SkinnedMeshRenderer_GetClip(uint64_t id, char* outBuffer, int capacity) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshData* data = c ? SkinOf(*c) : nullptr;
			const int clip = data ? SkinnedMeshAnimationSystem::ResolveClip(*c, *data) : -1;
			return ScriptInterop::CopyStringToBuffer(clip >= 0 ? std::string_view(data->Clips[static_cast<size_t>(clip)].Name) : std::string_view{}, outBuffer, capacity);
		}
		int Funke_SkinnedMeshRenderer_GetClipCount(uint64_t id) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshData* data = c ? SkinOf(*c) : nullptr;
			return data ? static_cast<int>(data->Clips.size()) : 0;
		}
		int Funke_SkinnedMeshRenderer_GetClipName(uint64_t id, int index, char* outBuffer, int capacity) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshData* data = c ? SkinOf(*c) : nullptr;
			const bool valid = data && index >= 0 && static_cast<size_t>(index) < data->Clips.size();
			return ScriptInterop::CopyStringToBuffer(valid ? std::string_view(data->Clips[static_cast<size_t>(index)].Name) : std::string_view{}, outBuffer, capacity);
		}
		float Funke_SkinnedMeshRenderer_GetClipDuration(uint64_t id, int index) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshData* data = c ? SkinOf(*c) : nullptr;
			const bool valid = data && index >= 0 && static_cast<size_t>(index) < data->Clips.size();
			return valid ? data->Clips[static_cast<size_t>(index)].Duration : 0.0f;
		}
		// World position, forward (-Z) and up (+Y) of a bone or any other model node in the current pose:
		// 9 floats. Returns 0 when the node doesn't exist.
		int Funke_SkinnedMeshRenderer_GetBone(uint64_t id, const char* bone, float* values, int count) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!bone || !ResolveEntityReference(id, scene, handle) || !scene->IsValid(handle)) return 0;
			const auto* c = scene->GetRegistry().try_get<SkinnedMeshRendererComponent>(handle);
			const MeshAsset* asset = c ? MeshLibrary::Get(c->Model) : nullptr;
			const SkinnedMeshData* data = asset ? asset->Skin.get() : nullptr;
			const int node = data ? data->FindNode(bone) : -1;
			if (node < 0) return 0;
			const auto& registry = scene->GetRegistry();
			const glm::mat4 modelWorld = registry.all_of<Transform3DComponent>(handle)
				? Transform3DHierarchySystem::ComputeWorldMatrix(registry, handle) : glm::mat4(1.0f);
			// The drawn pose, so attachments stay on a model whose pose is held back far away or off screen.
			const SkeletalPoseRequest drawn = SkinnedMeshAnimationSystem::GetDrawnPose(*c, *data);
			glm::mat4 nodeModel(1.0f);
			if (!SkeletalAnimation::FindNodeMatrix(asset->Skin, drawn, static_cast<size_t>(node), nodeModel)) {
				thread_local std::vector<glm::mat4> nodes;
				thread_local std::vector<NodePose> pose, previousPose;
				SkeletalAnimation::EvaluatePose(*data, drawn, nodes, pose, previousPose);
				SkeletalAnimation::StoreNodeMatrices(asset->Skin, drawn, nodes);
				nodeModel = nodes[static_cast<size_t>(node)];
			}
			const glm::mat4 world = modelWorld * nodeModel;
			const glm::vec3 forward = glm::normalize(-glm::vec3(world[2]));
			const glm::vec3 up = glm::normalize(glm::vec3(world[1]));
			PackedWriter out{ values, count };
			for (int i = 0; i < 3; ++i) out.Put(world[3][i]);
			for (int i = 0; i < 3; ++i) out.Put(forward[i]);
			for (int i = 0; i < 3; ++i) out.Put(up[i]);
			return 1;
		}
		bool HasMorph(const SkinnedMeshData* data, std::string_view name) {
			return data && std::any_of(data->MorphTargets.begin(), data->MorphTargets.end(), [&](const MorphTarget& t) { return t.Name == name; });
		}
		int Funke_SkinnedMeshRenderer_GetMorphCount(uint64_t id) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshData* data = c ? SkinOf(*c) : nullptr;
			return data ? static_cast<int>(data->MorphTargets.size()) : 0;
		}
		int Funke_SkinnedMeshRenderer_GetMorphName(uint64_t id, int index, char* outBuffer, int capacity) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshData* data = c ? SkinOf(*c) : nullptr;
			const bool valid = data && index >= 0 && static_cast<size_t>(index) < data->MorphTargets.size();
			return ScriptInterop::CopyStringToBuffer(valid ? std::string_view(data->MorphTargets[static_cast<size_t>(index)].Name) : std::string_view{}, outBuffer, capacity);
		}
		int Funke_SkinnedMeshRenderer_GetMorphWeight(uint64_t id, const char* name, float* outWeight) {
			const auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			const SkinnedMeshData* data = c ? SkinOf(*c) : nullptr;
			float weight = 0.0f;
			const bool found = data && name && SkinnedMeshAnimationSystem::GetMorphWeight(*c, *data, name, weight);
			if (outWeight) *outWeight = weight;
			return found ? 1 : 0;
		}
		int Funke_SkinnedMeshRenderer_SetMorphWeight(uint64_t id, const char* name, float weight) {
			auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			if (!c || !name || !*name || !std::isfinite(weight)) return 0;
			c->SetMorphWeight(name, weight);
			return HasMorph(SkinOf(*c), name) ? 1 : 0;
		}
		void Funke_SkinnedMeshRenderer_ClearMorphWeight(uint64_t id, const char* name) {
			auto* c = Resolve<SkinnedMeshRendererComponent>(id);
			if (!c) return;
			if (name) c->ClearMorphWeight(name);
			else c->MorphWeights.clear();
		}
		int Funke_Renderer3D_Prewarm(uint64_t id) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			Application* app = Application::GetInstance();
			Renderer3D* renderer = app ? app->GetRenderer3D() : nullptr;
			if (!renderer || !ResolveEntityReference(id, scene, handle) || !scene->IsValid(handle)) return 0;
			return static_cast<int>(renderer->Prewarm(*scene, handle));
		}
		int Funke_Renderer3D_PrewarmScene(const char* sceneName) {
			Application* app = Application::GetInstance();
			Renderer3D* renderer = app ? app->GetRenderer3D() : nullptr;
			const std::shared_ptr<Scene> scene = sceneName ? SceneManager::GetLoadedScene(sceneName).lock() : nullptr;
			if (!renderer || !scene) return 0;
			return static_cast<int>(renderer->Prewarm(*scene, entt::null));
		}
        struct RendererSlots {
            uint64_t Model = 0;
            ModelMaterialOverrides* Overrides = nullptr;
        };
        RendererSlots ResolveRendererSlots(uint64_t id, int kind) {
            if (kind == 0) { if (auto* c = Resolve<MeshRendererComponent>(id)) return {c->CustomMesh, &c->MaterialOverrides}; }
            if (kind == 1) { if (auto* c = Resolve<SkinnedMeshRendererComponent>(id)) return {c->Model, &c->MaterialOverrides}; }
            return {};
        }
        const ImportedMeshMaterial* ResolveRendererSlot(const RendererSlots& renderer, int slot) {
            const auto* asset = MeshLibrary::Get(renderer.Model);
            return asset && slot >= 0 && static_cast<size_t>(slot) < asset->Materials.size() ? &asset->Materials[slot] : nullptr;
        }
        int Funke_MeshRenderer_GetMaterialSlotCount(uint64_t id, int kind) {
            const auto renderer = ResolveRendererSlots(id, kind);
            const auto* asset = MeshLibrary::Get(renderer.Model);
            return asset ? static_cast<int>(asset->Materials.size()) : 0;
        }
        int Funke_MeshRenderer_GetMaterialSlotName(uint64_t id, int kind, int slot, char* buffer, int capacity) {
            const auto* material = ResolveRendererSlot(ResolveRendererSlots(id, kind), slot);
            if (!material) return ScriptInterop::CopyStringToBuffer({}, buffer, capacity);
            const std::string name = !material->Name.empty() ? material->Name : material->Key == "default" ? "Default" : "Material " + std::to_string(slot);
            return ScriptInterop::CopyStringToBuffer(name, buffer, capacity);
        }
        uint64_t Funke_MeshRenderer_GetMaterialSlotOverride(uint64_t id, int kind, int slot) {
            const auto renderer = ResolveRendererSlots(id, kind);
            const auto* material = ResolveRendererSlot(renderer, slot);
            return material ? renderer.Overrides->Get(renderer.Model, material->Key) : 0;
        }
        int Funke_MeshRenderer_SetMaterialSlotOverride(uint64_t id, int kind, int slot, uint64_t guid) {
            const auto renderer = ResolveRendererSlots(id, kind);
            const auto* material = ResolveRendererSlot(renderer, slot);
            if (!material || !renderer.Overrides) return 0;
            renderer.Overrides->Set(renderer.Model, material->Key, guid);
            return 1;
        }

	}

	// Entity.SetParent(worldPositionStays): keeps the Transform3D world pose across the reparent.
	bool SetParentKeepingWorld3D(Scene& scene, EntityHandle handle, Entity newParent)
	{
		if (!scene.HasComponent<Transform3DComponent>(handle)) return false;
		// Not WorldMatrix: that is the last Propagate's cache and misses moves the script made since.
		const entt::registry& registry = scene.GetRegistry();
		const glm::mat4 world = Transform3DHierarchySystem::ComputeWorldMatrix(registry, handle);

		Entity entity = scene.GetEntity(handle);
		entity.SetParent(newParent);

		// The parent SetParent actually kept: it refuses cycles and foreign scenes.
		const Entity parent = entity.GetParent();
		const glm::mat4 parentWorld = parent.IsValid()
			? Transform3DHierarchySystem::ComputeWorldMatrix(registry, parent.GetHandle())
			: glm::mat4(1.0f);
		// A zero-scaled parent has no inverse; keep the local transform rather than writing NaNs.
		if (std::abs(glm::determinant(glm::mat3(parentWorld))) < 1e-12f) return true;

		auto& transform = scene.GetComponent<Transform3DComponent>(handle);
		Transform3DComponent::Decompose(glm::inverse(parentWorld) * world, transform.Position, transform.Rotation, transform.Scale);
		transform.WorldMatrix = world;
		return true;
	}

	void Populate3DBindings(NativeBindings& b) {
#define FNK_ASSIGN_BINDING(slot) b.slot = FNK_GUARDED_BINDING(Funke_##slot);
		FNK_FOR_EACH_3D_BINDING(FNK_ASSIGN_BINDING)
#undef FNK_ASSIGN_BINDING
	}
}
