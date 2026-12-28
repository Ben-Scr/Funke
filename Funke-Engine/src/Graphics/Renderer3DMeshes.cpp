#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/Graphics/MaterialInstanceValuesComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/PhysicsLayerComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/FramebufferCache.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/SurfacePick3D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Scene/EntityPicker3D.hpp"
#include "Scene/Scene.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <glm/gtc/constants.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstdlib>
#include <cstring>
#include <bit>
#include <limits>
#include <optional>
#if defined(__EMSCRIPTEN__) && !defined(__wasm64__)
#include <emscripten/emscripten.h>
#include <cstddef>
#endif
#if defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif

namespace Funke {
	using namespace Renderer3DDetail;

#if defined(__EMSCRIPTEN__) && !defined(__wasm64__)
	// Cross the Wasm boundary once per draw list. The pass and all handles stay alive
	// for this synchronous call. Match the binding changes in the generic encoder.
	EM_JS(void, FunkeWeb_DrawMeshes, (void* passHandle, void* instances, const void* draws, unsigned count), {
		const pass = WebGPU.getJsObject(passHandle);
		const words = HEAPU32;
		let pipeline = 0, frame = 0, material = 0, reflection = 0, vertices = 0, indices = 0;
		pass.setVertexBuffer(1, WebGPU.getJsObject(instances));
		let i = draws >>> 2;
		for (const end = i + count * 10; i < end; i += 10) {
			if (pipeline !== words[i]) {
				pipeline = words[i];
				pass.setPipeline(WebGPU.getJsObject(pipeline));
				frame = material = 0;
			}
			if (frame !== words[i + 1]) {
				frame = words[i + 1];
				pass.setBindGroup(0, WebGPU.getJsObject(frame));
			}
			if (words[i + 2] && material !== words[i + 2]) {
				material = words[i + 2];
				pass.setBindGroup(1, WebGPU.getJsObject(material));
			}
			if (words[i + 9] && reflection !== words[i + 9]) {
				reflection = words[i + 9];
				pass.setBindGroup(3, WebGPU.getJsObject(reflection));
			}
			if (vertices !== words[i + 3]) {
				vertices = words[i + 3];
				pass.setVertexBuffer(0, WebGPU.getJsObject(vertices));
			}
			if (indices !== words[i + 4]) {
				indices = words[i + 4];
				pass.setIndexBuffer(WebGPU.getJsObject(indices), 'uint32');
			}
			pass.drawIndexed(words[i + 5], words[i + 6], words[i + 8], 0, words[i + 7]);
		}
	});

	void Renderer3D::GpuState::EncodeBundleDraws(const DirectDrawEncoder& encoder, const BundlePassKey& key,
		const std::vector<BundleDraw>& draws) {
		static_assert(sizeof(BundleDraw) == 40 && offsetof(BundleDraw, Pipeline) == 0
			&& offsetof(BundleDraw, FrameGroup) == 4 && offsetof(BundleDraw, MaterialGroup) == 8
			&& offsetof(BundleDraw, Vertices) == 12 && offsetof(BundleDraw, Indices) == 16
			&& offsetof(BundleDraw, IndexCount) == 20 && offsetof(BundleDraw, InstanceCount) == 24
			&& offsetof(BundleDraw, FirstInstance) == 28 && offsetof(BundleDraw, FirstIndex) == 32
			&& offsetof(BundleDraw, ReflectionGroup) == 36);
		FunkeWeb_DrawMeshes(encoder.Handle, key.Instances, draws.data(), static_cast<unsigned>(draws.size()));
	}
#endif

	namespace {
		bool SameInstance(const MeshInstance& a, const MeshInstance& b) {
#if defined(__wasm_simd128__)
			// Compare complete records in parallel without a byte loop in the Wasm C library.
			static_assert(sizeof(MeshInstance) % 16 == 0);
			const auto* left = reinterpret_cast<const unsigned char*>(&a);
			const auto* right = reinterpret_cast<const unsigned char*>(&b);
			v128_t diff = wasm_i32x4_splat(0);
			for (size_t offset = 0; offset < sizeof(MeshInstance); offset += 16) {
				diff = wasm_v128_or(diff, wasm_v128_xor(wasm_v128_load(left + offset), wasm_v128_load(right + offset)));
			}
			return !wasm_v128_any_true(diff);
#else
			return std::memcmp(&a, &b, sizeof(MeshInstance)) == 0;
#endif
		}

		uint64_t MakeDrawKey(size_t mesh, bool castsShadow, uint32_t textureSlot) {
			return (static_cast<uint64_t>(mesh) << 40) | (static_cast<uint64_t>(castsShadow ? 0 : 1) << 32) | textureSlot;
		}
		size_t KeyMesh(uint64_t key) { return static_cast<size_t>(key >> 40); }
		bool KeyCastsShadow(uint64_t key) { return ((key >> 32) & 1) == 0; }
		// Bit 33: outside the camera frustum, drawn only into the shadow map.
		constexpr uint64_t k_KeyHiddenBit = uint64_t(1) << 33;
		bool KeyHidden(uint64_t key) { return (key & k_KeyHiddenBit) != 0; }

		uint32_t KeyTextureSlot(uint64_t key) { return static_cast<uint32_t>(key & 0xFFFFFFFFu); }
	}

	void Renderer3D::GpuState::GroupOpaqueItems(size_t count) {
		// Thousands of items share few batches: rank the batches, then sort small ranks instead of whole items.
		if (count < 2) return;
		const size_t mask = std::bit_ceil(count * 2) - 1;
		GroupTable.assign(mask + 1, UINT32_MAX);
		ItemGroups.clear();
		GroupOfItem.resize(count);
		for (size_t i = 0; i < count; ++i) {
			const DrawItem& item = DrawItems[i];
			const uint64_t pipeline = uint64_t(item.Reflection) << 40 | uint64_t(item.Custom) << 8 | static_cast<uint64_t>(item.Pass);
			const uint64_t hash = (item.Key ^ pipeline * 0xD6E8FEB86659FD93ull) * 0x9E3779B97F4A7C15ull;
			size_t slot = static_cast<size_t>(hash >> 32) & mask;
			while (GroupTable[slot] != UINT32_MAX
				&& (ItemGroups[GroupTable[slot]].Key != item.Key || ItemGroups[GroupTable[slot]].Pipeline != pipeline)) {
				slot = (slot + 1) & mask;
			}
			if (GroupTable[slot] == UINT32_MAX) {
				GroupTable[slot] = static_cast<uint32_t>(ItemGroups.size());
				ItemGroups.push_back({ pipeline, item.Key, GroupTable[slot] });
			}
			GroupOfItem[i] = GroupTable[slot];
		}
		std::sort(ItemGroups.begin(), ItemGroups.end(), [](const ItemGroup& a, const ItemGroup& b) {
			return a.Pipeline != b.Pipeline ? a.Pipeline < b.Pipeline : a.Key < b.Key;
		});
		// The table is free again: it now holds each batch's rank.
		for (size_t rank = 0; rank < ItemGroups.size(); ++rank) GroupTable[ItemGroups[rank].Id] = static_cast<uint32_t>(rank);
		ItemRanks.resize(count);
		for (size_t i = 0; i < count; ++i) ItemRanks[i] = { GroupTable[GroupOfItem[i]], static_cast<uint32_t>(i) };
		// Items of one batch stay in the order this sort gives them: it decides which of two coplanar surfaces shows.
		std::sort(ItemRanks.begin(), ItemRanks.end(), [](const ItemRank& a, const ItemRank& b) { return a.Rank < b.Rank; });
		OrderedItems.assign(DrawItems.begin(), DrawItems.begin() + static_cast<ptrdiff_t>(count));
		for (size_t i = 0; i < count; ++i) DrawItems[i] = OrderedItems[ItemRanks[i].Index];
	}

	bool Renderer3D::GpuState::UploadInstances(const wgpu::Queue& queue) {
		// Compare in GPU order. Coalesce nearby edits but keep distant ones separate
		// so a few moving objects do not force a full-scene upload.
		constexpr size_t maxWrites = 64;
		constexpr size_t gapBytes = 4096;
		struct Range { size_t First, End; };
		std::array<Range, maxWrites> ranges;
		size_t count = 0;
		const size_t previous = InstanceUpload.size();
		bool sameCasterModels = previous == DrawItems.size();
		InstanceUpload.resize(DrawItems.size());
		for (size_t i = 0; i < DrawItems.size(); ++i) {
			const auto& item = DrawItems[i];
			const auto& current = Instances[item.Instance];
			auto& uploaded = InstanceUpload[i];
			if (i < previous && SameInstance(uploaded, current)) continue;

			if (sameCasterModels && (item.Cascades || item.LocalTiles)
				&& std::memcmp(uploaded.Model, current.Model, sizeof(current.Model)) != 0) {
				sameCasterModels = false;
			}
			uploaded = current;
			if (count == 0 || (count < maxWrites && (i - ranges[count - 1].End) * sizeof(MeshInstance) > gapBytes)) {
				ranges[count++] = { i, i + 1 };
			}
			else {
				ranges[count - 1].End = i + 1;
			}
		}

		size_t changedBytes = 0;
		for (size_t i = 0; i < count; ++i) {
			const auto [first, end] = ranges[i];
			const size_t bytes = (end - first) * sizeof(MeshInstance);
			queue.WriteBuffer(InstanceBuffer, first * sizeof(MeshInstance), InstanceUpload.data() + first, bytes);
			changedBytes += bytes;
		}
		FUNKE_PROFILE_VALUE("Renderer3D.InstanceUploadBytes", float(changedBytes));
		return sameCasterModels;
	}

	Renderer3D::GpuState::ShadowAction Renderer3D::GpuState::PrepareShadows(bool sameCasterModels,
		size_t sunCount, const Lighting3D::ShadowCascadeSet& cascades, size_t tileCount,
		const std::array<glm::mat4, k_LocalShadowTiles>& localMatrices) {
		const size_t instanceCount = DrawItems.size();
		// A changing texture can affect alpha-tested depth without changing the bind group.
		// Only reuse shadows when no such sampling, custom deformation or skinning is involved.
		auto& history = PreviousShadows;
		const bool cacheable = (sunCount || tileCount) && FrameCustoms.empty() && SkinnedCandidates.empty();
		bool reuseShadows = sameCasterModels && history.Valid
			&& history.Cascades == sunCount && history.LocalTiles == tileCount && history.Casters.size() == instanceCount;
		history.Valid = false;
		if (!cacheable) return ShadowAction::Render;
		history.Cascades = sunCount;
		history.LocalTiles = tileCount;
		for (size_t i = 0; i < sunCount; ++i) {
			const auto& matrix = cascades.Cascades[i].ViewProjection;
			if (reuseShadows && history.Sun[i] != matrix) reuseShadows = false;
			history.Sun[i] = matrix;
		}
		for (size_t i = 0; i < tileCount; ++i) {
			if (reuseShadows && history.Local[i] != localMatrices[i]) reuseShadows = false;
			history.Local[i] = localMatrices[i];
		}
		history.Casters.resize(instanceCount);
		for (size_t i = 0; i < instanceCount; ++i) {
			const auto& item = DrawItems[i];
			if ((item.Cascades || item.LocalTiles) && !item.DepthOnlyShadow) {
				return ShadowAction::Render;
			}
			const auto slot = KeyMesh(item.Key);
			const auto& mesh = *FrameMeshes[slot];
			const ShadowCaster caster{ mesh.GeometryVersion ? mesh.GeometryVersion : slot + 1,
				mesh.FirstIndex, mesh.IndexCount, item.Cascades, item.LocalTiles };
			if (reuseShadows && history.Casters[i] != caster) reuseShadows = false;
			history.Casters[i] = caster;
		}
		return reuseShadows ? ShadowAction::Reuse : ShadowAction::RenderAndCache;
	}

	// What the surface pick reuses from the RenderMeshes call that just drew the view.
	struct Renderer3D::SurfacePickFrame {
		uint32_t TargetWidth;
		uint32_t TargetHeight;
		const FrameUniforms& Frame;
		const wgpu::BindGroup& FrameGroup;
		const Camera3DView& View;
	};

	bool Renderer3D::SunShadowReadAnywhere() const {
		if (m_Gpu->MeshesReadSunShadow) return true;
		const PostProcessing2DComponent* settings = m_PostProcess && m_PostProcess->Active ? m_PostProcess->Settings : nullptr;
		if (!settings) return false;
		for (size_t i = 0, count = settings->EffectCount(); i < count; ++i) {
			if (settings->CustomEffects[i] == 0 || (settings->DisabledEffects & (1u << i))) continue;
			const Material* material = MaterialLibrary::Get(settings->CustomEffects[i]);
			const CustomShaderProgram* program = material && material->Shader != 0 ? CustomShaderGpu::GetProgram(material->Shader, ShaderTarget::PostProcess) : nullptr;
			if (program && program->Description.ReadsSunShadow) return true;
		}
		return false;
	}

	void Renderer3D::RenderMeshes(std::span<Scene* const> scenes, const Camera3DView& view, const MirrorPass* mirror) {
		GpuState& gpu = *m_Gpu;
		const auto meshesOf = [](Scene& scene) {
			return std::as_const(scene.GetRegistry()).view<const MeshRendererComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
		};
		const auto skinnedOf = [](Scene& scene) {
			return std::as_const(scene.GetRegistry()).view<const SkinnedMeshRendererComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
		};
		if (std::none_of(scenes.begin(), scenes.end(), [&](Scene* scene) {
			const auto meshes = meshesOf(*scene);
			const auto skinned = skinnedOf(*scene);
			return meshes.begin() != meshes.end() || skinned.begin() != skinned.end();
		})) return;
		if (gpu.MeshSubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
		wgpu::Device device = WebGPUBackend::GetDevice();
		if (!device) return;
		// Editor Triangle/Mixed draw modes: black edges instead of shaded surfaces, depth tested against what is already drawn.
		const bool wireframe = RenderApi::GetPolygonMode() == PolygonMode::Wireframe;
		// A mirrored pass selects lights, shadow cascades and LODs like its main view, in the main view's render origin.
		const Camera3DView& mainView = mirror ? *mirror->Main : view;
		const glm::vec3 origin = mainView.RenderOrigin();
        const glm::mat4 relativeView = view.RelativeView(origin);
        const glm::vec3 cameraPosition = view.RelativePosition(origin);
        const FrustumPlanes cameraFrustum = ExtractFrustum(view.Projection * relativeView);
		const glm::mat4 mainRelativeView = mirror ? mainView.RelativeView(origin) : relativeView;
		const glm::vec3 mainCameraPosition = mirror ? mainView.RelativePosition(origin) : cameraPosition;
		const FrustumPlanes mainFrustum = mirror ? ExtractFrustum(mainView.Projection * mainRelativeView) : cameraFrustum;
		const std::span<Scene* const> lightScenes = GetLightScenes(*scenes.front());
		const SceneLighting lighting = m_ViewOptions.Lighting
			? CollectLights(lightScenes, mainCameraPosition, mainFrustum, m_Settings.MaxLights, origin) : SceneLighting{};
		const uint32_t shadowResolution = m_ViewOptions.Shadows && m_ViewOptions.Lighting
			? std::min(GetShadowMapResolution(m_Settings.ShadowQuality), WebGPUBackend::GetMaxTextureDimension2D()) : 0;
		const bool shadowsEnabled = !wireframe && shadowResolution > 0 && lighting.ShadowedLight >= 0;
		const Lighting3D::ShadowAtlasLayout shadowAtlas = Lighting3D::GetShadowAtlasLayout(shadowResolution, m_Settings.ShadowCascades);
		// Light probe captures share one sun map over everything the probes see, whatever the cascade settings.
		LightProbeCapture* const probeCapture = mirror ? mirror->Probes : nullptr;
		const float shadowDistance = probeCapture ? probeCapture->Reach * 2.0f : m_Settings.ShadowDistance;
		const Lighting3D::ShadowCascadeSet cascades = shadowsEnabled && probeCapture
			? Lighting3D::ComputeShadowCascades(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -probeCapture->Reach)) * relativeView,
				glm::orthoRH_ZO(-probeCapture->Reach, probeCapture->Reach, -probeCapture->Reach, probeCapture->Reach, 0.0f, shadowDistance),
				lighting.Selected[static_cast<size_t>(lighting.ShadowedLight)].Direction, shadowDistance, 1, shadowAtlas.TileSize, glm::dvec3(origin))
			: shadowsEnabled
			? Lighting3D::ComputeShadowCascades(mainRelativeView, mainView.Projection,
				lighting.Selected[static_cast<size_t>(lighting.ShadowedLight)].Direction, m_Settings.ShadowDistance,
				m_Settings.ShadowCascades, shadowAtlas.TileSize, glm::dvec3(origin)) : Lighting3D::ShadowCascadeSet{};
		const size_t cascadeCount = static_cast<size_t>(cascades.Count);
		std::array<FrustumPlanes, Lighting3D::k_MaxShadowCascades> candidateShadowFrustums;
		for (size_t i = 0; i < cascadeCount; ++i) candidateShadowFrustums[i] = ExtractFrustum(cascades.Cascades[i].ViewProjection);

		// Casters whose shadow the view cannot show stay out of the sun's map. Mirrored passes and probes shade other places.
		std::array<Lighting3D::ShadowCasterRegion, Lighting3D::k_MaxShadowCascades> casterRegions;
		if (shadowsEnabled && !mirror && !SunShadowReadAnywhere()) {
			const float reach = std::tan(glm::radians(std::clamp(lighting.Selected[static_cast<size_t>(lighting.ShadowedLight)].AngularSize, 0.0f, 20.0f)) * 0.5f);
			for (size_t i = 0; i < cascadeCount; ++i) {
				const Lighting3D::ShadowCascade& cascade = cascades.Cascades[i];
				// softShadow's widest search, its smallest filter with the normal offset, and pixels on a triangle's edge.
				const float filter = std::min(256.0f * cascades.Cascades[0].TexelWorldSize, reach * cascade.DepthRange)
					+ 5.0f * cascade.TexelWorldSize + 0.002f * cascade.FarDistance;
				casterRegions[i] = Lighting3D::ComputeShadowCasterRegion(mainRelativeView, mainView.Projection,
					lighting.Selected[static_cast<size_t>(lighting.ShadowedLight)].Direction, cascades, static_cast<int>(i), filter);
			}
		}

		// Point/spot shadows: the per-view tile budget of their own atlas, nearest lights first.
		const Lighting3D::ShadowAtlasLayout localAtlas = Lighting3D::GetLocalShadowAtlasLayout(
			wireframe ? 0u : shadowResolution, WebGPUBackend::GetMaxTextureDimension2D());
		const Lighting3D::LocalShadowBudget localBudget = localAtlas.TileSize > 0
			? Lighting3D::AllocateLocalShadows(lighting.Selected) : Lighting3D::LocalShadowBudget{};
		const size_t localTileCount = static_cast<size_t>(localBudget.TilesUsed);
		LocalShadowUniforms localShadows{};
		std::array<glm::mat4, k_LocalShadowTiles> localTileMatrices{};
		std::array<FrustumPlanes, k_LocalShadowTiles> localShadowFrustums;
		for (const Lighting3D::LocalShadowAssignment& assignment : localBudget.Assigned) {
			const Lighting3D::LightCandidate& light = lighting.Selected[static_cast<size_t>(assignment.Light)];
			for (int face = 0; face < assignment.TileCount; ++face) {
				const int tile = assignment.FirstTile + face;
				const size_t slot = static_cast<size_t>(tile);
				const Lighting3D::LocalShadowView tileView = light.Type == Lighting3D::LightType::Point
					? Lighting3D::ComputePointShadowView(light.Position, face, light.ShadowNearPlane, light.Range, localAtlas.TileSize)
					: Lighting3D::ComputeSpotShadowView(light.Position, light.Direction, light.CosOuter, light.ShadowNearPlane, light.Range, localAtlas.TileSize);
				const float bias = std::max(light.ShadowBias, 0.0f);
				localTileMatrices[slot] = tileView.ViewProjection;
				localShadowFrustums[slot] = ExtractFrustum(tileView.ViewProjection);
				localShadows.Matrices[slot] = Lighting3D::ToShadowAtlasMatrix(tileView.ViewProjection, localAtlas, tile);
				localShadows.Rects[slot] = Lighting3D::GetShadowAtlasTileRect(localAtlas, tile);
				localShadows.Params[slot] = glm::vec4(tileView.TexelSizePerDistance, bias, bias * 1.5f, 0.0f);
			}
		}
		if (localAtlas.TileSize > 0) {
			localShadows.Atlas = glm::vec4(1.0f / static_cast<float>(localAtlas.Width), 1.0f / static_cast<float>(localAtlas.Height),
				static_cast<float>(localTileCount), 0.0f);
		}
		m_LocalShadowStats = { static_cast<uint32_t>(localBudget.Requested), static_cast<uint32_t>(localBudget.Assigned.size()),
			static_cast<uint32_t>(localBudget.Dropped), static_cast<uint32_t>(localBudget.TilesUsed), localAtlas.TileSize };
		FUNKE_PROFILE_VALUE("Renderer3D.LocalShadowTiles", float(localBudget.TilesUsed));
		FUNKE_PROFILE_VALUE("Renderer3D.LocalShadowsDropped", float(localBudget.Dropped));
		if (static_cast<uint32_t>(localBudget.Dropped) != m_ReportedLocalShadowDrops) {
			m_ReportedLocalShadowDrops = static_cast<uint32_t>(localBudget.Dropped);
			if (localBudget.Dropped > 0) {
				FNK_CORE_WARN_TAG("Renderer3D", "{} of {} shadow-casting point/spot lights exceed the shadow budget ({} tiles: point light 6, spot light 1) and render without shadows; the nearest ones keep theirs",
					localBudget.Dropped, localBudget.Requested, Lighting3D::k_LocalShadowTileBudget);
			}
		}

		gpu.LightProbeBounds.clear();
		gpu.FrameTextures.clear();
		ResetFrameLookup(gpu.FrameTextureSlots);
		gpu.FrameMeshes.clear();
		gpu.FrameSkinning.clear();
		ResetFrameLookup(gpu.FrameMeshSlots);
		gpu.FrameCustoms.clear();
		gpu.FrameMaterials.clear();
		gpu.FrameParts.clear();
		ResetFrameLookup(gpu.FrameMaterialSlots);
		ResetFrameLookup(gpu.FrameImportedMaterialSlots);
		ResetFrameLookup(gpu.FramePartRanges);
		ResetFrameLookup(gpu.FrameMeshAssets);
		for (const auto& primitive : gpu.Meshes) gpu.FrameMeshes.push_back(&primitive);
		// Shaded custom pipelines only: wireframe edges and the standard shader draw the undisplaced mesh.
		const Scene* const outlineScene = !mirror && view.Outline && view.Outline->Wireframe == wireframe ? view.Outline->Owner : nullptr;
		bool hasOutline = false;
		const Scene* pickScene = nullptr;
		if (!mirror && !wireframe && m_SurfacePick) {
			for (const Scene* scene : scenes) if (m_SurfacePick->IsArmedFor(*scene)) pickScene = scene;
		}
		const bool surfacePick = pickScene != nullptr;
		gpu.PickCandidates.clear();
		EntityHandle submitEntity = entt::null;
		// The scene being submitted: the drawn ones, then the view's other scenes, which only cast shadows into them.
		Scene* submitScene = nullptr;
		const entt::registry* submitRegistry = nullptr;
		bool submitVisible = false;
		uint8_t submitReflection = 0;
		bool anyCaster = false;
		bool hasDepthOnly = false, hasCoverage = false;
		bool anyLocalCaster = false;
		bool hadCandidates = false;
		gpu.FrameSubmeshes.clear();
		gpu.FrameSubmeshSlots.clear();
		auto textureSlot = [&](wgpu::BindGroup group, bool doubleSided, bool backFacesFirst = false) {
			const uint64_t key = reinterpret_cast<uintptr_t>(group.Get());
			auto [it, inserted] = gpu.FrameTextureSlots.emplace(key, static_cast<uint32_t>(gpu.FrameTextures.size()));
			if (inserted) gpu.FrameTextures.push_back({ group, doubleSided, backFacesFirst });
			return it->second;
		};

		// Frame slot of a mesh asset's shared GPU copy; nullopt when it cannot draw.
		auto customMeshSlot = [&](uint64_t guid, const MeshAsset& asset) -> std::optional<size_t> {
			auto slot = gpu.FrameMeshSlots.find(guid);
			if (slot == gpu.FrameMeshSlots.end()) {
				const auto* buffers = gpu.ResolveCustomMesh(device, guid, asset, wireframe);
				if (!buffers) return std::nullopt;
				slot = gpu.FrameMeshSlots.emplace(guid, static_cast<uint32_t>(gpu.FrameMeshes.size())).first;
				gpu.FrameMeshes.push_back(buffers);
			}
			return slot->second;
		};

		using RenderTransformCache = GpuState::RenderTransformCache;
		using WorldEntry = RenderTransformCache::Entry;
		const entt::storage_for_t<HierarchyComponent>* hierarchy = nullptr;
		auto openWorlds = [](Scene& owner) {
			auto& ownerRegistry = owner.GetRegistry();
			auto* cache = ownerRegistry.ctx().find<RenderTransformCache>();
			if (!cache) cache = &ownerRegistry.ctx().emplace<RenderTransformCache>();
			if (const size_t entities = ownerRegistry.storage<EntityHandle>().size(); cache->Entries.size() < entities) {
				cache->Entries.resize(entities + entities / 2);
			}
			return cache;
		};
		RenderTransformCache* worlds = nullptr;
		const auto isDrawn = [&](const Scene* scene) { return std::find(scenes.begin(), scenes.end(), scene) != scenes.end(); };
		auto submitFrom = [&](Scene& owner) {
			submitScene = &owner;
			submitRegistry = &owner.GetRegistry();
			submitVisible = isDrawn(&owner);
			submitReflection = mirror ? uint8_t(0) : gpu.FindReflection(owner);
			hierarchy = submitRegistry->storage<HierarchyComponent>();
			worlds = openWorlds(owner);
		};
		auto computeWorld = [&](EntityHandle entity, const Transform3DComponent& transform, WorldEntry& entry) {
			// A root already has a float local basis. Only parent chains need
			// double-precision composition before subtracting the render origin.
			if (!hierarchy || !hierarchy->contains(entity) || hierarchy->get(entity).Parent == entt::null) {
				const glm::mat4 world = transform.GetLocalMatrix();
				entry.Basis = glm::mat3(world);
				entry.Translation = glm::dvec3(world[3]);
			}
			else {
				const glm::dmat4 world = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(*submitRegistry, entity);
				entry.Basis = glm::mat3(world);
				entry.Translation = glm::dvec3(world[3]);
			}
			entry.Normal = glm::transpose(glm::inverse(entry.Basis));
			entry.Entity = entity;
			entry.Version = transform.WorldVersion;
		};
		WorldEntry uncached;
		auto isCurrent = [&](EntityHandle entity, const Transform3DComponent& transform) {
			const size_t index = entt::to_entity(entity);
			return index < worlds->Entries.size() && transform.WorldVersion != 0
				&& worlds->Entries[index].Version == transform.WorldVersion && worlds->Entries[index].Entity == entity;
		};
		// Valid until the next call: transforms the hierarchy pass never reaches share one scratch entry.
		auto worldOf = [&](EntityHandle entity, const Transform3DComponent& transform) -> const WorldEntry& {
			const size_t index = entt::to_entity(entity);
			if (isCurrent(entity, transform)) return worlds->Entries[index];
			WorldEntry& entry = transform.WorldVersion != 0 && index < worlds->Entries.size() ? worlds->Entries[index] : uncached;
			computeWorld(entity, transform, entry);
			return entry;
		};
		auto relativeWorld = [&](const WorldEntry& entry) {
			glm::mat4 world(entry.Basis);
			world[3] = glm::vec4(glm::vec3(entry.Translation - glm::dvec3(origin)), 1.0f);
			return world;
		};
		auto updateStaleWorlds = [&](const auto& meshes) {
			if (!JobSystem::CanParallelize(ParallelWorkload::Rendering3D) || meshes.size_hint() < 8192) return;
			gpu.StaleTransforms.clear();
			size_t parented = 0;
			for (EntityHandle entity : meshes) {
				const auto& transform = meshes.template get<const Transform3DComponent>(entity);
				if (transform.WorldVersion == 0 || entt::to_entity(entity) >= worlds->Entries.size() || isCurrent(entity, transform)) continue;
				gpu.StaleTransforms.push_back(entity);
				if (hierarchy && hierarchy->contains(entity) && hierarchy->get(entity).Parent != entt::null) ++parented;
			}
			if (gpu.StaleTransforms.size() >= 32768 || parented >= 8192) {
				ParallelFor(size_t(0), gpu.StaleTransforms.size(), [&](size_t i) {
					const EntityHandle entity = gpu.StaleTransforms[i];
					computeWorld(entity, submitRegistry->get<Transform3DComponent>(entity), worlds->Entries[entt::to_entity(entity)]);
				}, 512);
			}
		};
		gpu.SkinnedCandidates.clear();
		gpu.PendingPoses.clear();
		const auto now = std::chrono::steady_clock::now();
		auto addSkinned = [&](Scene& owner, const auto& view, bool castersOnly) {
			for (EntityHandle entity : view) {
				if (EditorVisibility::IsHidden(owner.GetRegistry(), entity)) continue;
				const auto& renderer = view.template get<const SkinnedMeshRendererComponent>(entity);
				if (castersOnly && !renderer.CastShadows) continue;
				const MeshAsset* asset = MeshLibrary::Get(renderer.Model);
				if (!asset) continue;
				auto* entry = asset->Skin ? &gpu.ResolveSkinnedPose({ &owner, static_cast<uint32_t>(entity) }, renderer, *asset, now) : nullptr;
				gpu.SkinnedCandidates.push_back({ &owner, entity, &renderer, asset, entry });
			}
		};
		for (Scene* scene : scenes) addSkinned(*scene, skinnedOf(*scene), false);
		const bool foreignCasters = lightScenes.size() > scenes.size() && (shadowsEnabled || localTileCount > 0);
		if (foreignCasters) {
			for (Scene* other : lightScenes) if (!isDrawn(other)) addSkinned(*other, skinnedOf(*other), true);
		}
		// Cache insertion and asset resolution finish before workers touch individual pose entries.
		gpu.EvaluatePendingPoses();
        static const Material k_FallbackMaterial;
		auto inMirrorLayers = [&](EntityHandle entity) {
			const auto* layer = submitRegistry->try_get<PhysicsLayerComponent>(entity);
			return ((layer ? layer->Mask : uint64_t(1)) & mirror->LayerMask) != 0;
		};

		// Frame slot of a material: an asset by GUID, or one inside a model file.
		auto frameMaterial = [&](uint64_t guid, const ImportedMeshMaterial* imported) -> uint32_t {
			auto& slots = imported ? gpu.FrameImportedMaterialSlots : gpu.FrameMaterialSlots;
			auto [slot, inserted] = slots.try_emplace(imported ? reinterpret_cast<uintptr_t>(imported) : guid,
				static_cast<uint32_t>(gpu.FrameMaterials.size()));
			if (!inserted) return slot->second;
			auto& prepared = gpu.FrameMaterials.emplace_back();
			prepared.Guid = guid;
			prepared.Value = imported ? &imported->Surface : MaterialLibrary::Get(guid);
			const Material* material = prepared.Value ? prepared.Value : &k_FallbackMaterial;
			// A user shader replaces the standard one; its color input is the renderer's Color alone.
			prepared.Program = material->Shader != 0 && m_ViewOptions.Lighting && m_ViewOptions.AllowsShader(material->Shader) && gpu.CustomBindings.IsInitialized()
				? CustomShaderGpu::GetProgram(material->Shader, ShaderTarget::Mesh3D) : nullptr;
			if (prepared.Program && prepared.Program->Description.ReadsSunShadow && !gpu.MeshesReadSunShadow) {
				gpu.MeshesReadSunShadow = true;
				casterRegions = {};
			}
			prepared.Transparent = prepared.Program ? prepared.Program->Description.Blend != ShaderBlend::Opaque
				: material->Surface == MaterialSurface::Transparent;
			prepared.WeightedBlended = !prepared.Program && IsWeightedBlended(*material);
			prepared.ShadowOff = !prepared.Program && material->Surface == MaterialSurface::Transparent
				&& material->TransparentShadows == TransparentShadowMode::None;
			if (prepared.Program) {
				prepared.Emissive.w = material->Fog ? 1.0f : 0.0f;
				prepared.InstanceValues = PackInstanceValues(*material, prepared.Program->Description);
			}
			else {
				prepared.Color = ToVec4(material->BaseColor);
				prepared.Emissive = glm::vec4((material->LinearColorFactors ? glm::vec3(ToVec4(material->EmissiveColor)) : Lighting3D::SrgbToLinear(material->EmissiveColor)) * std::max(material->EmissiveIntensity, 0.0f),
					material->Fog ? 1.0f : 0.0f);
				prepared.Surface = { material->Metallic, material->Roughness, material->Lit ? 1.0f : 0.0f, static_cast<float>(material->Surface) };
				prepared.UvTransform = { material->Tiling.x, material->Tiling.y, material->Offset.x, material->Offset.y };
			}
			return slot->second;
		};
		auto deforms = [&](const GpuState::FrameMaterial& material) {
			return material.Program && material.Program->Description.HasVertexFunction;
		};

		struct Culled {
			glm::vec3 Center, Extent;
			MeshVisibility Visibility;
			uint8_t LocalTiles = 0;
			bool IsNeeded() const { return Visibility.IsNeeded() || LocalTiles != 0; }
		};
		auto cull = [&](const glm::vec3& localCenter, const glm::vec3& localExtent, const glm::mat4& world, bool cullable, bool castShadows) {
			// Arvo: the world AABB of a transformed local box.
			Culled result;
			result.Center = glm::vec3(world * glm::vec4(localCenter, 1.0f));
			result.Extent = glm::abs(glm::vec3(world[0])) * localExtent.x + glm::abs(glm::vec3(world[1])) * localExtent.y
				+ glm::abs(glm::vec3(world[2])) * localExtent.z;
			result.Visibility = ClassifyMeshVisibility(cameraFrustum,
				shadowsEnabled ? candidateShadowFrustums.data() : nullptr, cascadeCount, result.Center, result.Extent, cullable, castShadows);
			if (cullable && result.Visibility.CastsShadow) {
				for (size_t i = 0; i < cascadeCount; ++i) {
					if ((result.Visibility.Cascades >> i & 1) && !casterRegions[i].Contains(result.Center, result.Extent)) result.Visibility.Cascades &= static_cast<uint8_t>(~(1u << i));
				}
				result.Visibility.CastsShadow = result.Visibility.Cascades != 0;
			}
			if (!submitVisible) result.Visibility.Visible = false;
			if (castShadows) {
				for (size_t tile = 0; tile < localTileCount; ++tile) {
					if (!cullable || IntersectsFrustum(localShadowFrustums[tile], result.Center, result.Extent)) result.LocalTiles |= static_cast<uint8_t>(1u << tile);
				}
			}
			return result;
		};

		// One renderer: its box, transform and flags are shared by every submesh.
		struct Submission {
			glm::vec3 LocalCenter, LocalExtent;
			glm::mat4 World;
			const glm::mat3& Normal;
			const Color& Tint;
			bool Lit, CastShadows, Cullable;
			Culled Shared;
		};
		auto submit = [&](const Submission& item, uint32_t materialSlot, auto&& resolveMesh, const ImportedMeshMaterial* imported = nullptr, const MeshAsset* model = nullptr, uint64_t modelGuid = 0) {
			auto& prepared = gpu.FrameMaterials[materialSlot];
			const CustomShaderProgram* program = prepared.Program;
			const glm::mat4& world = item.World;
			const Color& color = item.Tint;
			Culled culled = item.Shared;
			if (deforms(prepared)) {
				culled = cull(item.LocalCenter, item.LocalExtent + glm::vec3(program->Description.Displacement), world,
					item.Cullable && program->Description.Displacement > 0.0f, item.CastShadows);
			}
			MeshVisibility& visibility = culled.Visibility;
			if (prepared.ShadowOff) {
				visibility.CastsShadow = false;
				visibility.Cascades = 0;
				culled.LocalTiles = 0;
			}
			// Surfaces that read the reflection or the scene behind, and other layers, stay out of the mirror image but
			// still cast the shadows the main view samples.
			if (mirror && visibility.Visible && ((program && (program->Description.ReadsReflection || program->Description.ReadsScene))
				|| !inMirrorLayers(submitEntity))) {
				visibility.Visible = false;
			}
			if (!culled.IsNeeded()) return;
			const glm::vec3& worldCenter = culled.Center;
			const glm::vec3& worldExtent = culled.Extent;
			const uint8_t localTiles = culled.LocalTiles;
			const std::optional<size_t> meshIndex = resolveMesh();
			if (!meshIndex) return;
			if (!prepared.ResourcesResolved) {
				const Material* material = prepared.Value ? prepared.Value : &k_FallbackMaterial;
				if (program) {
					prepared.Custom = static_cast<uint32_t>(gpu.FrameCustoms.size()) + 1;
					gpu.FrameCustoms.push_back({ prepared.Guid, material, program, nullptr, nullptr });
				}
				else {
					std::array<uint64_t, 5> textures{};
					if (imported && model) {
						const auto& images = gpu.ResolveModelTextures(modelGuid, *model);
						for (size_t i = 0; i < textures.size(); ++i) {
							const int32_t image = imported->Textures[i];
							if (image >= 0 && static_cast<size_t>(image) < images.size() && images[image]) textures[i] = images[image]->GetHandle();
						}
					}
					else {
						const uint64_t ids[] = { material->BaseColorTexture, material->NormalTexture, material->MetallicRoughnessTexture, material->EmissiveTexture, material->OcclusionTexture };
						for (size_t i = 0; i < textures.size(); ++i) {
							if (ids[i] == 0) continue;
							auto* texture = TextureManager::GetTexture(gpu.ResolveMaterialTexture(ids[i]));
							if (texture && texture->IsValid()) textures[i] = texture->GetHandle();
						}
					}
					prepared.Pass = ColorPass(material->Surface, textures);
					prepared.TextureSlot = textureSlot(gpu.GetMaterialBindGroup(device, textures, *material), material->DoubleSided, BackFacesFirst(*material));
				}
				prepared.ResourcesResolved = true;
			}
			const auto instanceIndex = static_cast<uint32_t>(gpu.Instances.size());
			MeshInstance& instance = gpu.Instances.emplace_back();
			for (int i = 0; i < 4; ++i) instance.Model[i] = world[i];
			for (int i = 0; i < 3; ++i) instance.Normal[i] = glm::vec4(item.Normal[i], 0.0f);
			instance.Color = prepared.Color * (prepared.Value && prepared.Value->LinearColorFactors
				? glm::vec4(Lighting3D::SrgbToLinear(color), color.a) : ToVec4(color));
			instance.Emissive = prepared.Emissive;
			instance.Surface = prepared.Surface;
			instance.UvTransform = prepared.UvTransform;
			if (program && program->Description.InstanceFloats > 0) {
				instance.Custom = prepared.InstanceValues;
				if (const auto* values = submitEntity == entt::null ? nullptr : submitRegistry->try_get<MaterialInstanceValuesComponent>(submitEntity)) {
					ApplyInstanceValues(program->Description, *values, instance.Custom);
				}
			}
			if (!prepared.Value) instance.Surface.z = item.Lit ? 1.0f : 0.0f;
			if (!m_ViewOptions.Lighting) instance.Surface.z = 0.0f;

			const glm::vec3 toCamera = worldCenter - cameraPosition;
			DrawItem draw{ MakeDrawKey(*meshIndex, visibility.CastsShadow, prepared.TextureSlot), instanceIndex,
				glm::dot(toCamera, toCamera), prepared.Transparent,
				!program && instance.Surface.w == static_cast<float>(MaterialSurface::Opaque), prepared.Pass, prepared.Custom };
			// Preserve the early camera test; the shadow map can still fail to initialize below.
			if (!visibility.Visible) draw.Key |= k_KeyHiddenBit;
			draw.Cascades = visibility.Cascades;
			draw.LocalTiles = localTiles;
			if (draw.Cascades || draw.LocalTiles) {
				hasDepthOnly |= draw.DepthOnlyShadow;
				hasCoverage |= !draw.DepthOnlyShadow;
			}
			draw.WeightedBlended = prepared.WeightedBlended;
			draw.Outlined = submitScene == outlineScene && visibility.Visible && view.Outline->Entities.contains(submitEntity);
			hasOutline |= draw.Outlined;
			if (program && program->Description.ReadsReflection) draw.Reflection = submitReflection;
			if (submitScene == pickScene && visibility.Visible && program && program->Description.HasVertexFunction) {
				gpu.PickCandidates.push_back({ draw.Instance, submitEntity, worldCenter, worldExtent });
			}
			gpu.DrawItems.push_back(draw);
			if (probeCapture) {
				const bool bounded = item.Cullable && (!deforms(prepared) || program->Description.Displacement > 0.0f);
				gpu.LightProbeBounds.push_back({ worldCenter, bounded ? worldExtent : glm::vec3(std::numeric_limits<float>::infinity()) });
			}
			anyCaster |= visibility.CastsShadow;
			anyLocalCaster |= localTiles != 0;
		};

		// Submeshes of a model with the materials one set of overrides selects.
		auto frameParts = [&](const MeshAsset& asset, uint64_t modelGuid, const ModelMaterialOverrides& overrides, uint64_t overridesModel) {
			const bool overridden = overridesModel != 0 && overrides.Model == overridesModel;
			const uint64_t key = modelGuid ^ (overridden ? overrides.SlotsHash * 0x9E3779B97F4A7C15ull : 0);
			if (const auto found = gpu.FramePartRanges.find(key); found != gpu.FramePartRanges.end()) return found->second;
			GpuState::FramePartRange range{ static_cast<uint32_t>(gpu.FrameParts.size()) };
			for (const auto& submesh : asset.Submeshes) {
				if (submesh.MaterialIndex >= asset.Materials.size()) continue;
				const auto& own = asset.Materials[submesh.MaterialIndex];
				const uint64_t guid = overridden ? overrides.Get(overridesModel, own.Key) : 0;
				const auto* imported = guid == 0 ? &own : nullptr;
				const uint32_t material = frameMaterial(guid, imported);
				range.Deforms |= deforms(gpu.FrameMaterials[material]);
				gpu.FrameParts.push_back({ imported, material, submesh.FirstIndex, submesh.IndexCount });
			}
			range.Count = static_cast<uint32_t>(gpu.FrameParts.size()) - range.First;
			gpu.FramePartRanges.emplace(key, range);
			return range;
		};

		// ownBuffers: resolve returns buffers of this renderer alone (a skinned pose).
		auto submitParts = [&](const glm::vec3& localMin, const glm::vec3& localMax, const WorldEntry& transform,
			uint64_t material, const Color& color, bool lit, bool shadows, bool cullable, bool ownBuffers,
			const MeshAsset* asset, uint64_t modelGuid, const ModelMaterialOverrides& overrides, uint64_t overridesModel, auto&& resolve) {
			anyCaster |= shadows;
			hadCandidates |= submitVisible;
			Submission item{ (localMin + localMax) * 0.5f, (localMax - localMin) * 0.5f, relativeWorld(transform), transform.Normal,
				color, lit, shadows, cullable };
			item.Shared = cull(item.LocalCenter, item.LocalExtent, item.World, cullable, shadows);
			if (!asset || asset->Submeshes.empty() || material != 0 || wireframe) {
				const uint32_t slot = frameMaterial(material, nullptr);
				if (item.Shared.IsNeeded() || deforms(gpu.FrameMaterials[slot])) submit(item, slot, resolve);
				return;
			}
			const auto parts = frameParts(*asset, modelGuid, overrides, overridesModel ? overridesModel : modelGuid);
			if (!item.Shared.IsNeeded() && !parts.Deforms) return;
			std::optional<size_t> base;
			for (uint32_t i = 0; i < parts.Count; ++i) {
				auto& part = gpu.FrameParts[parts.First + i];
				submit(item, part.Material, [&]() -> std::optional<size_t> {
					if (!ownBuffers && part.Slot != UINT32_MAX) return part.Slot;
					if (!base) base = resolve();
					if (!base) return std::nullopt;
					const auto key = std::make_pair(*base, part.FirstIndex);
					if (auto found = gpu.FrameSubmeshSlots.find(key); found != gpu.FrameSubmeshSlots.end()) {
						if (!ownBuffers) part.Slot = static_cast<uint32_t>(found->second);
						return found->second;
					}
					const auto* source = gpu.FrameMeshes[*base];
					auto& entry = gpu.FrameSubmeshes.emplace_back(GpuState::SubmeshBuffers{ *source, source });
					entry.Buffers.FirstIndex = part.FirstIndex;
					entry.Buffers.IndexCount = part.IndexCount;
					const size_t slot = gpu.FrameMeshes.size();
					gpu.FrameMeshes.push_back(&entry.Buffers);
					gpu.FrameSkinning.resize(gpu.FrameMeshes.size());
					gpu.FrameSkinning[slot] = gpu.FrameSkinning[*base];
					gpu.FrameSubmeshSlots.emplace(key, slot);
					if (!ownBuffers) part.Slot = static_cast<uint32_t>(slot);
					return slot;
				}, part.Imported, asset, modelGuid);
			}
		};

		auto frameAsset = [&](uint64_t guid) {
			auto [found, inserted] = gpu.FrameMeshAssets.try_emplace(guid, nullptr);
			if (inserted) found->second = MeshLibrary::Get(guid);
			return found->second;
		};
		auto submitMesh = [&](EntityHandle entity, const MeshRendererComponent& renderer, const Transform3DComponent& transform) {
			size_t meshIndex = static_cast<size_t>(renderer.Mesh);
			glm::vec3 localMin(0.0f);
			glm::vec3 localMax(0.0f);
			const MeshAsset* asset = nullptr;
			const WorldEntry& world = worldOf(entity, transform);
			uint64_t meshGuid = renderer.CustomMesh;
			if (renderer.FarMesh) {
				auto& state = gpu.LodHistory[{ static_cast<uint64_t>(submitScene->GetSceneId()), mainView.LodViewId, entity }];
				const auto offset = glm::vec3(world.Translation - glm::dvec3(origin)) - mainCameraPosition;
				state.LastUsed = now;
				state.Far = renderer.UseFarMesh(glm::dot(offset, offset), state.Far);
				if (state.Far) {
					const auto* farAsset = frameAsset(renderer.FarMesh);
					if (farAsset && glm::all(glm::lessThanEqual(farAsset->BoundsMin, farAsset->BoundsMax))
						&& std::isfinite(glm::length(farAsset->BoundsMax - farAsset->BoundsMin))) {
						asset = farAsset;
						meshGuid = renderer.FarMesh;
					}
				}
			}
			const bool debug = renderer.DebugLod && renderer.FarMesh;
			const Color tint = !debug ? renderer.Color : asset ? Color(1, 0.34f, 0.04f, 1) : Color(0.1f, 1, 0.2f, 1);
			if (meshGuid != 0) {
				if (!asset) asset = frameAsset(meshGuid);
				if (!asset) return;
				localMin = asset->BoundsMin;
				localMax = asset->BoundsMax;
			}
			else if (meshIndex >= k_MeshTypeCount) {
				return;
			}
			else {
				localMin = gpu.MeshBoundsMin[meshIndex];
				localMax = gpu.MeshBoundsMax[meshIndex];
			}
			submitEntity = entity;
			submitParts(localMin, localMax, world, debug ? 0 : renderer.Material, tint, !debug && renderer.Lit,
				renderer.CastShadows, true, false, debug ? nullptr : asset, meshGuid,
				renderer.MaterialOverrides, renderer.CustomMesh, // the far mesh shares the slot names of the main one
				[&]() -> std::optional<size_t> {
					return asset ? customMeshSlot(meshGuid, *asset) : std::optional<size_t>(meshIndex);
				});
		};
		// Reuse only the built-in opaque material. Asset lifetimes, LODs, shadows and
		// editor passes keep their normal per-view submission and resource resolution.
		auto& previous = gpu.Primitives;
		bool cacheable = scenes.size() == 1 && !mirror && !wireframe && !outlineScene && !surfacePick
			&& !shadowsEnabled && !localTileCount && gpu.SkinnedCandidates.empty();
		auto primitive = [](const MeshRendererComponent& renderer, const Transform3DComponent& transform) {
			return transform.WorldVersion && !renderer.Material && !renderer.CustomMesh && !renderer.FarMesh
				&& static_cast<size_t>(renderer.Mesh) < k_MeshTypeCount;
		};
		const glm::mat4 viewProjection = view.Projection * relativeView;
		bool instancesChanged = false;
		auto reusePrimitives = [&]() {
			if (!cacheable || !previous.Valid || previous.ViewProjection != viewProjection || previous.Origin != origin
				|| previous.SceneId != static_cast<uint64_t>(scenes.front()->GetSceneId())
				|| previous.Generation != scenes.front()->GetContentGeneration()) return false;
			submitFrom(*scenes.front());
			const auto meshes = meshesOf(*submitScene);
			size_t index = 0;
			for (EntityHandle entity : meshes) {
				if (EditorVisibility::IsHidden(*submitRegistry, entity)) continue;
				if (index == previous.Inputs.size()) return false;
				auto& input = previous.Inputs[index++];
				const auto [renderer, transform] = meshes.get<const MeshRendererComponent, const Transform3DComponent>(entity);
				if (input.Entity != entity || !primitive(renderer, transform) || input.Mesh != renderer.Mesh
					|| input.Lit != (renderer.Lit && m_ViewOptions.Lighting) || input.Tint != ToVec4(renderer.Color)) return false;
				if (input.WorldVersion == transform.WorldVersion) continue;

				// Moving a primitive changes its instance data, but only a visibility
				// transition changes the membership or order of the opaque batches.
				const auto mesh = static_cast<size_t>(renderer.Mesh);
				const auto& entry = worldOf(entity, transform);
				const auto world = relativeWorld(entry);
				const auto& min = gpu.MeshBoundsMin[mesh];
				const auto& max = gpu.MeshBoundsMax[mesh];
				const auto bounds = cull((min + max) * 0.5f, (max - min) * 0.5f, world, true, false);
				if (bounds.Visibility.Visible != (input.Instance != UINT32_MAX)) return false;
				input.WorldVersion = transform.WorldVersion;
				if (!bounds.Visibility.Visible) continue;
				auto& instance = gpu.Instances[input.Instance];
				for (int i = 0; i < 4; ++i) instance.Model[i] = world[i];
				for (int i = 0; i < 3; ++i) instance.Normal[i] = glm::vec4(entry.Normal[i], 0.0f);
				instancesChanged = true;
			}
			if (index != previous.Inputs.size()) return false;
			// The single fallback binding always occupies slot zero. Reacquire it
			// through the normal resource cache even when the draw list is unchanged.
			textureSlot(gpu.GetMaterialBindGroup(device, {}, k_FallbackMaterial), k_FallbackMaterial.DoubleSided,
				BackFacesFirst(k_FallbackMaterial));
			return true;
		};
		const bool reused = reusePrimitives();
		previous.Valid = false; // Only publish after the instance buffer is ready.
		if (!reused) {
			gpu.Instances.clear();
			gpu.DrawItems.clear();
			previous.Inputs.clear();
			for (Scene* scene : scenes) {
				submitFrom(*scene);
				const auto meshes = meshesOf(*scene);
				updateStaleWorlds(meshes);
				for (EntityHandle entity : meshes) {
					if (EditorVisibility::IsHidden(*submitRegistry, entity)) continue;
					const auto [renderer, transform] = meshes.get<const MeshRendererComponent, const Transform3DComponent>(entity);
					const size_t first = gpu.Instances.size();
					submitMesh(entity, renderer, transform);
					cacheable = cacheable && primitive(renderer, transform);
					if (cacheable) {
						previous.Inputs.push_back({ entity, transform.WorldVersion,
							first == gpu.Instances.size() ? UINT32_MAX : static_cast<uint32_t>(first),
							renderer.Mesh, renderer.Lit && m_ViewOptions.Lighting, ToVec4(renderer.Color) });
					}
				}
			}
		}
		if (foreignCasters) {
			for (Scene* other : lightScenes) {
				if (isDrawn(other)) continue;
				submitFrom(*other);
				const auto casters = meshesOf(*other);
				for (EntityHandle entity : casters) {
					const auto& renderer = casters.get<const MeshRendererComponent>(entity);
					if (renderer.CastShadows && !EditorVisibility::IsHidden(*submitRegistry, entity)) submitMesh(entity, renderer, casters.get<const Transform3DComponent>(entity));
				}
			}
		}

		for (const auto& candidate : gpu.SkinnedCandidates) {
			const EntityHandle entity = candidate.Entity;
			const auto& renderer = *candidate.Renderer;
			const MeshAsset* asset = candidate.Asset;
			GpuState::SkinnedEntry* skinnedEntry = candidate.Entry;
			glm::vec3 localMin = asset->BoundsMin;
			glm::vec3 localMax = asset->BoundsMax;
			bool cullable = true;
			if (skinnedEntry) {
				const auto& entry = *skinnedEntry;
				localMin = entry.BoundsMin;
				localMax = entry.BoundsMax;
				cullable = entry.Cullable;
			}
			submitEntity = entity;
			if (submitScene != candidate.Owner) submitFrom(*candidate.Owner);
			submitParts(localMin, localMax, worldOf(entity, submitRegistry->get<Transform3DComponent>(entity)),
				renderer.Material, renderer.Color, renderer.Lit, renderer.CastShadows, cullable, skinnedEntry != nullptr, asset, renderer.Model,
				renderer.MaterialOverrides, renderer.Model, [&]() -> std::optional<size_t> {
					const auto shared = customMeshSlot(renderer.Model, *asset);
					if (!shared || !skinnedEntry) return shared;
					const auto& sharedBuffers = *gpu.FrameMeshes[*shared];
					skinnedEntry->Buffers.Indices = sharedBuffers.Indices;
					skinnedEntry->Buffers.IndexCount = sharedBuffers.IndexCount;
					skinnedEntry->Buffers.WireIndices = sharedBuffers.WireIndices;
					skinnedEntry->Buffers.WireIndexCount = sharedBuffers.WireIndexCount;
					const size_t meshIndex = gpu.FrameMeshes.size();
					gpu.FrameMeshes.push_back(&skinnedEntry->Buffers);
					gpu.FrameSkinning.resize(gpu.FrameMeshes.size());
					gpu.FrameSkinning[meshIndex] = { asset, skinnedEntry };
					return meshIndex;
				});
		}
		if (gpu.Instances.empty() && (!hadCandidates || !(m_PostProcess && m_PostProcess->Active))) return;

		// Wireframe draws and passes of their own go straight into the target.
		const auto target = WebGPUBackend::BeginRenderToCurrentTarget(!wireframe);
		if (!target.Valid) return;
		MultisampledScenePass* const queued = wireframe ? nullptr : QueuedScenePass(target);
		gpu.ScenePass = queued;
		const ShaderGlobals globals = CustomMaterialBindings::MakeGlobals(view.View, view.Projection, view.Position, target.Width, target.Height);
		if (!gpu.FrameCustoms.empty()) gpu.CustomBindings.FlushForGlobals(globals);

		wgpu::Queue queue = WebGPUBackend::GetQueue();
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!queue || !encoder) return;

		m_LightCount = std::max(m_LightCount, static_cast<uint32_t>(lighting.Selected.size()));
		for (size_t i = 0; i < lighting.Selected.size(); ++i) {
			const Lighting3D::LightCandidate& light = lighting.Selected[i];
			GpuLight& out = gpu.LightUpload[i];
			out.PositionRange = glm::vec4(light.Position, light.Range);
			out.DirectionType = glm::vec4(light.Direction, static_cast<float>(light.Type));
			out.Radiance = glm::vec4(light.Radiance, 0.0f);
			out.Spot = glm::vec4(light.CosInner, light.CosOuter, -1.0f, 0.0f);
		}

		const Camera3DEnvironment& environment = view.Environment;
		const bool skyAmbient = environment.Background == CameraBackground::Skybox && environment.SkyAmbient > 0.0f;
		FrameUniforms frame{};
		frame.ViewProjection = view.Projection * relativeView;
		frame.CameraPosition = glm::vec4(view.Position, m_Settings.Exposure);
        frame.WorldOrigin = glm::vec4(origin, 0.0f);
        frame.RelativeCameraPosition = glm::vec4(cameraPosition, 0.0f);
		frame.Ambient = glm::vec4(lighting.FlatAmbient, skyAmbient ? environment.SkyAmbient : 0.0f);
		frame.SkyTop = glm::vec4(Lighting3D::SrgbToLinear(environment.SkyTop), 1.0f);
		frame.SkyHorizon = glm::vec4(Lighting3D::SrgbToLinear(environment.SkyHorizon), 1.0f);
		frame.SkyGround = glm::vec4(Lighting3D::SrgbToLinear(environment.SkyGround), 1.0f);
		const float toneMapping = m_PostProcess && m_PostProcess->Active && m_PostProcess->SceneInputs.HdrToneMapping > 0.0f
			&& target.ColorFormat == wgpu::TextureFormat::RGBA16Float ? m_PostProcess->SceneInputs.HdrToneMapping : static_cast<float>(m_Settings.ToneMapping);
		frame.Params = glm::vec4(static_cast<float>(lighting.Selected.size()), toneMapping,
			IsSrgbFormat(target.ColorFormat) ? 0.0f : 1.0f, -1.0f);
		if (mirror && mirror->LinearOutput) {
			frame.CameraPosition.w = 1.0f;
			frame.Params.y = -1.0f;
			frame.Params.z = 0.0f;
		}

		const bool shadowPipelinesReady = (!hasDepthOnly || gpu.GetShadowPipeline(device, true))
			&& (!hasCoverage || gpu.GetShadowPipeline(device, false));
		// Shadow pass for the main directional light.
		wgpu::TextureView shadowView = gpu.DummyShadowView;
		if (!wireframe && shadowResolution > 0 && lighting.ShadowedLight >= 0 && anyCaster) {
			wgpu::TextureView map = gpu.EnsureShadowMap(device, shadowAtlas.Width, shadowAtlas.Height);
			if (map && shadowPipelinesReady) {
				frame.LightViewProjection = cascades.Cascades[0].ViewProjection;
				frame.Params.w = static_cast<float>(lighting.ShadowedLight);
				frame.ShadowParams = glm::vec4(1.0f / static_cast<float>(shadowAtlas.Width), 1.0f / static_cast<float>(shadowAtlas.Height),
					static_cast<float>(cascades.Count), shadowDistance);
				const float penumbra = m_Settings.SoftShadows == SoftShadowsQualityLevel::Off ? 0.0f
					: 2.0f * std::tan(glm::radians(std::clamp(lighting.Selected[lighting.ShadowedLight].AngularSize, 0.0f, 20.0f)) * 0.5f);
				frame.FogParams.z = static_cast<float>(m_Settings.SoftShadows);
				for (size_t i = 0; i < cascadeCount; ++i) {
					const Lighting3D::ShadowCascade& cascade = cascades.Cascades[i];
					frame.ShadowMatrices[i] = Lighting3D::ToShadowAtlasMatrix(cascade.ViewProjection, shadowAtlas, static_cast<int>(i));
					frame.CascadeRects[i] = Lighting3D::GetShadowAtlasTileRect(shadowAtlas, static_cast<int>(i));
					frame.CascadeParams[i] = glm::vec4(cascade.TexelWorldSize / std::max(cascade.DepthRange, 1e-4f),
						cascade.TexelWorldSize * 1.5f, cascade.FarDistance,
						// The filter radius is half the penumbra's width.
						0.5f * penumbra * cascade.DepthRange / std::max(cascade.TexelWorldSize, 1e-6f));
				}
				shadowView = map;
			}
		}
		else if (m_Settings.ShadowQuality == ShadowQualityLevel::Off && gpu.ShadowView) {
			gpu.ReleaseShadowMap();
		}
		wgpu::TextureView localShadowView = gpu.DummyShadowView;
		if (localTileCount > 0 && anyLocalCaster) {
			wgpu::TextureView map = gpu.EnsureLocalShadowMap(device, localAtlas.Width, localAtlas.Height);
			if (map && shadowPipelinesReady) localShadowView = map;
		}
		else if (m_Settings.ShadowQuality == ShadowQualityLevel::Off && gpu.LocalShadowView) {
			gpu.ReleaseLocalShadowMap();
		}
		const bool localShadowPass = localShadowView.Get() != gpu.DummyShadowView.Get();
		if (localShadowPass) {
			for (const Lighting3D::LocalShadowAssignment& assignment : localBudget.Assigned) {
				gpu.LightUpload[static_cast<size_t>(assignment.Light)].Spot.z = static_cast<float>(assignment.FirstTile);
			}
		}
		{
			FUNKE_PROFILE_SCOPE("Renderer3D.Cull");
			const bool shadowPass = frame.Params.w >= 0.0f;
			anyCaster = false;
			std::erase_if(gpu.DrawItems, [&](DrawItem& item) {
				// The early tests used these same camera/light matrices and displacement bounds.
				// Only shadow-map/pipeline availability can invalidate an accepted caster now.
				const MeshVisibility visibility{ !KeyHidden(item.Key), shadowPass && KeyCastsShadow(item.Key) };
				if (!visibility.CastsShadow) {
					item.Key |= uint64_t(1) << 32;
					item.Cascades = 0;
				}
				anyCaster |= visibility.CastsShadow;
				if (!localShadowPass) item.LocalTiles = 0;
				return !visibility.IsNeeded() && item.LocalTiles == 0;
			});
			// Post effects can sample sun visibility even when the map contains no casters.
			if (!anyCaster && !(m_PostProcess && m_PostProcess->Active)) {
				frame.Params.w = -1.0f;
				frame.ShadowParams = glm::vec4(0.0f);
				shadowView = gpu.DummyShadowView;
			}
		}
		if (!mirror && m_PostProcess && m_PostProcess->Active) {
			auto& inputs = m_PostProcess->SceneInputs;
			inputs.View = relativeView;
			inputs.Projection = view.Projection;
			inputs.Position = cameraPosition;
            inputs.WorldOrigin = origin;
			// One cascade fills the whole map, so its atlas matrix is the plain light matrix.
			inputs.LightViewProjection = frame.ShadowMatrices[0];
			inputs.ShadowParams = frame.ShadowParams;
			inputs.ShadowMatrices = frame.ShadowMatrices;
			inputs.CascadeRects = frame.CascadeRects;
			inputs.CascadeParams = frame.CascadeParams;
			inputs.Shadow = shadowView;
			if (frame.Params.w >= 0.0f) {
				const auto& sun = lighting.Selected[static_cast<size_t>(lighting.ShadowedLight)];
				inputs.SunDirection = glm::vec4(-sun.Direction, 1.0f);
				inputs.SunRadiance = glm::vec4(sun.Radiance, 1.0f);
			}
		}

		if (gpu.DrawItems.empty()) {
			if (frame.Params.w >= 0.0f) {
				wgpu::RenderPassDepthStencilAttachment depth{};
				depth.view = shadowView;
				depth.depthLoadOp = wgpu::LoadOp::Clear;
				depth.depthClearValue = 1.0f;
				depth.depthStoreOp = wgpu::StoreOp::Store;
				wgpu::RenderPassDescriptor desc{};
				gpu.PreviousShadows.Valid = false;
				desc.label = "renderer3d-empty-shadow-map";
				desc.depthStencilAttachment = &depth;
				encoder.BeginRenderPass(&desc).End();
			}
			return;
		}

		// Opaque items batch by key; transparent ones follow, farthest first, so blending composites correctly.
		const auto firstTransparent = std::partition(gpu.DrawItems.begin(), gpu.DrawItems.end(),
			[](const DrawItem& item) { return !item.Transparent; });
		const size_t transparentBegin = static_cast<size_t>(firstTransparent - gpu.DrawItems.begin());
		if (!reused) gpu.GroupOpaqueItems(transparentBegin);
		// Weighted blended items go last and batch by key: their order does not matter.
		std::sort(firstTransparent, gpu.DrawItems.end(), [](const DrawItem& a, const DrawItem& b) {
			if (a.WeightedBlended != b.WeightedBlended) return b.WeightedBlended;
			if (a.WeightedBlended) return a.Key < b.Key;
			if (a.ViewDistanceSq != b.ViewDistanceSq) return a.ViewDistanceSq > b.ViewDistanceSq;
			if (a.Custom != b.Custom) return a.Custom < b.Custom;
			return a.Key < b.Key;
		});
		const size_t oitBegin = static_cast<size_t>(std::find_if(firstTransparent, gpu.DrawItems.end(),
			[](const DrawItem& item) { return item.WeightedBlended; }) - gpu.DrawItems.begin());

		wgpu::TextureView depthView = target.HasDepth ? target.DepthView : gpu.EnsureOwnDepth(device, target.Width, target.Height);
		struct FeatureScope {
			uint32_t& Features;
			~FeatureScope() { Features = MeshFeature_All; }
		} featureScope{ gpu.Features };
		if (gpu.SpecializesMeshes && !wireframe) {
			// Everything the frame uniforms written below can switch on has to be named here.
			uint32_t features = 0;
			const auto need = [&features](bool needed, uint32_t bits) { if (needed) features |= bits; };
			need(frame.Params.w >= 0.0f, MeshFeature_SunShadow);
			need(features != 0 && frame.CascadeParams[0].w > 0.0f, MeshFeature_SoftShadow);
			need(features != 0 && frame.ShadowParams.z > 1.5f, MeshFeature_Cascades);
			need(std::any_of(lighting.Selected.begin(), lighting.Selected.end(), [](const Lighting3D::LightCandidate& light) {
				return light.Type != Lighting3D::LightType::Directional; }), MeshFeature_LocalLights);
			need(localShadowPass, MeshFeature_LocalShadows);
			need(gpu.EnvironmentFrame.Params.x > 0.5f, MeshFeature_Environment);
			need(gpu.EnvironmentFrame.Params.w > 0.5f, MeshFeature_ReflectionProbes);
			need(!gpu.LightVolumeViews.empty(), MeshFeature_LightVolumes);
			need(m_Settings.AmbientOcclusion != AmbientOcclusionQualityLevel::Off, MeshFeature_AmbientOcclusion);
			need(m_Settings.IndirectDiffuse != IndirectDiffuseQualityLevel::Off, MeshFeature_IndirectDiffuse);
			need(environment.FogEnabled && m_ViewOptions.Fog, MeshFeature_Fog);
			gpu.Features = features;
		}
		if (!wireframe) {
			gpu.PrepareFramePipelines(device, target.ColorFormat, target.SampleCount, !mirror
				&& (m_Settings.AmbientOcclusion != AmbientOcclusionQualityLevel::Off || m_Settings.IndirectDiffuse != IndirectDiffuseQualityLevel::Off),
				!mirror && m_PostProcess && m_PostProcess->Active && m_PostProcess->Fog.Wanted ? &m_PostProcess->Fog : nullptr,
				!mirror && m_Settings.ScreenSpaceReflections != ScreenSpaceReflectionsQualityLevel::Off);
		}
		wgpu::RenderPipeline wirePipeline = wireframe ? gpu.GetWirePipeline(device, target.ColorFormat, target.SampleCount) : nullptr;
		wgpu::RenderPipeline transparentPipeline = !wireframe && transparentBegin < gpu.DrawItems.size()
			? gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount, true) : nullptr;
		if (!depthView || (wireframe && !wirePipeline)) return;
		if ((!wireframe || hasOutline) && !gpu.FrameCustoms.empty()) {
			gpu.ResolveFrameCustoms(target.ColorFormat, target.SampleCount);
			gpu.CustomBindings.WriteGlobals(globals);
		}
		gpu.FrameReflectionGroups.clear();
		if (!wireframe && std::any_of(gpu.FrameCustoms.begin(), gpu.FrameCustoms.end(), [](const FrameCustom& custom) {
				return custom.Program && custom.Program->Description.ReadsReflection; })) {
			gpu.PrepareReflectionGroups(device, mirror != nullptr, target.Width, target.Height);
		}
		const size_t instanceCount = gpu.DrawItems.size();
		const uint64_t instanceBytes = instanceCount * sizeof(MeshInstance);
		FUNKE_PROFILE_VALUE("Renderer3D.Lights", float(lighting.Selected.size()));
		if (Profiler::IsFrameCaptureEnabled()) {
			FUNKE_PROFILE_VALUE("Renderer3D.OffscreenCasters", float(std::count_if(gpu.DrawItems.begin(), gpu.DrawItems.end(),
				[](const DrawItem& item) { return KeyHidden(item.Key) && KeyCastsShadow(item.Key); })));
		}
		if (!gpu.InstanceBuffer || gpu.InstanceCapacity < instanceBytes) {
			gpu.InstanceUpload.clear();
			gpu.PreviousShadows.Valid = false;
		}
		if (!EnsureBuffer(device, gpu.InstanceBuffer, gpu.InstanceCapacity, instanceBytes, wgpu::BufferUsage::Vertex, "renderer3d-instances")) {
			FNK_CORE_WARN_TAG("Renderer3D", "Instance buffer too large ({} bytes); meshes skipped", instanceBytes);
			return;
		}

		GpuState::AmbientOcclusionRequest aoRequest;
		aoRequest.RelativeView = relativeView;
		aoRequest.ViewProjection = frame.ViewProjection;
		aoRequest.Projection = view.Projection;
		aoRequest.Quality = wireframe || mirror ? AmbientOcclusionQualityLevel::Off : m_Settings.AmbientOcclusion;
		aoRequest.Radius = m_Settings.AmbientOcclusionRadius;
		aoRequest.Intensity = m_Settings.AmbientOcclusionIntensity;
		aoRequest.OpaqueEnd = transparentBegin;
		aoRequest.TargetWidth = target.Width;
		aoRequest.TargetHeight = target.Height;
		// Indirect light reads back the drawn colour, which a single-sample swap chain cannot give.
		aoRequest.Prepass = !wireframe && !mirror && m_Settings.IndirectDiffuse != IndirectDiffuseQualityLevel::Off
			&& (target.SampleCount > 1 || !target.IsSwapChain);
		const wgpu::TextureView aoView = gpu.PrepareAmbientOcclusion(device, aoRequest, frame);
		GpuState::IndirectRequest indirectRequest;
		indirectRequest.Quality = aoRequest.Prepass ? m_Settings.IndirectDiffuse : IndirectDiffuseQualityLevel::Off;
		indirectRequest.Intensity = m_Settings.IndirectDiffuseIntensity;
		indirectRequest.Radius = m_Settings.IndirectDiffuseRadius;
		indirectRequest.ViewProjection = frame.ViewProjection;
		indirectRequest.Origin = origin;
		indirectRequest.Camera = cameraPosition;
		gpu.PrepareIndirect(device, indirectRequest, frame);
		wgpu::BindGroup frameGroup = gpu.GetFrameBindGroup(device, shadowView, localShadowView, aoView);
		if (!frameGroup) return;
		{
			FUNKE_PROFILE_SCOPE("Renderer3D.SkinningDispatch");
			wgpu::ComputePassEncoder skinPass;
			for (const DrawItem& item : gpu.DrawItems) {
				const size_t mesh = KeyMesh(item.Key);
				if (mesh < gpu.FrameSkinning.size() && gpu.FrameSkinning[mesh].Entry) {
					gpu.UpdateSkinnedVertices(device, encoder, skinPass, gpu.FrameSkinning[mesh]);
				}
			}
			if (skinPass) {
				skinPass.End();
				if (gpu.SkinTrace) gpu.SkinTrace->Resolve();
				gpu.SkinTrace.reset();
			}
		}

		for (auto& range : gpu.FrameSubmeshes) range.Buffers.Vertices = range.Source->Vertices;
		m_DrawCalls += gpu.EncodeAmbientOcclusion(device, encoder, frameGroup);

		if (environment.FogEnabled && m_ViewOptions.Fog) {
			frame.FogColor = glm::vec4(Lighting3D::SrgbToLinear(environment.FogColor), 1.0f);
			frame.FogParams = glm::vec4(environment.FogStart, std::max(environment.FogEnd, environment.FogStart + 0.01f),
				frame.FogParams.z, 0.0f);
		}
		m_DrawCalls += gpu.EncodeIndirect(device, encoder, frame);
		queue.WriteBuffer(gpu.FrameUniformBuffer, 0, &frame, sizeof(frame));
		queue.WriteBuffer(gpu.EnvironmentUniformBuffer, 0, &gpu.EnvironmentFrame, sizeof(gpu.EnvironmentFrame));
		gpu.WriteLightVolumes(queue, origin);
		if (!lighting.Selected.empty()) {
			queue.WriteBuffer(gpu.LightBuffer, 0, gpu.LightUpload.data(), lighting.Selected.size() * sizeof(GpuLight));
		}
		const bool sameCasterModels = (reused && !instancesChanged && gpu.InstanceUpload.size() == instanceCount)
			|| gpu.UploadInstances(queue);
		if (cacheable) {
			previous.ViewProjection = viewProjection;
			previous.Origin = origin;
			previous.SceneId = static_cast<uint64_t>(scenes.front()->GetSceneId());
			previous.Generation = scenes.front()->GetContentGeneration();
			previous.Valid = true;
		}
		const size_t sunCount = frame.Params.w >= 0.0f ? std::max<size_t>(cascadeCount, 1) : 0;
		const size_t localShadowTiles = localShadowPass ? localTileCount : 0;
		// This view's mirrored pass drew the shadow maps with these very matrices already.
		bool sharedShadows = !mirror && gpu.ReflectionShadows.Valid && gpu.ReflectionShadows.SunCount == sunCount
			&& gpu.ReflectionShadows.LocalTiles == localShadowTiles;
		for (size_t i = 0; sharedShadows && i < sunCount; ++i) sharedShadows = gpu.ReflectionShadows.Sun[i] == cascades.Cascades[i].ViewProjection;
		for (size_t i = 0; sharedShadows && i < localShadowTiles; ++i) sharedShadows = gpu.ReflectionShadows.Local[i] == localTileMatrices[i];
		gpu.ReflectionShadows.Valid = false;
		// The shadow cache compares against the casters of the pass that drew the maps last.
		if (!sharedShadows && gpu.ShadowsDrawnByMirror != (mirror != nullptr)) {
			gpu.ResetShadowBundles();
			gpu.ShadowsDrawnByMirror = mirror != nullptr;
		}
		const auto shadowAction = sharedShadows ? GpuState::ShadowAction::Reuse
			: gpu.PrepareShadows(sameCasterModels, sunCount, cascades, localShadowTiles, localTileMatrices);
		const bool reuseShadows = shadowAction == GpuState::ShadowAction::Reuse;
		if (localShadowPass) queue.WriteBuffer(gpu.LocalShadowBuffer, 0, &localShadows, sizeof(localShadows));

		const bool customShadows = std::any_of(gpu.FrameCustoms.begin(), gpu.FrameCustoms.end(),
			[](const FrameCustom& custom) { return static_cast<bool>(custom.ShadowPipeline); });
		const auto fallbackShadowGroup = !reuseShadows && !gpu.FrameCustoms.empty() && (sunCount || localShadowPass)
			? gpu.GetMaterialBindGroup(device, {}, k_FallbackMaterial) : wgpu::BindGroup{};
		// Draws one shadow view (cascade or point/spot tile) into its atlas tile: the casters castsHere accepts, through the
		// standard shadow pipeline or a custom shader's own entry points, batched like the color pass and kept in bundle.
		auto drawShadowView = [&](wgpu::RenderPassEncoder& shadowPass, GpuState::DrawBundleCache& bundle, const glm::uvec2& tile, uint32_t tileSize,
			wgpu::BindGroup standardGroup, wgpu::BindGroup customFrameGroup, size_t cutoutGroup, auto&& castsHere) {
			shadowPass.SetViewport(static_cast<float>(tile.x), static_cast<float>(tile.y),
				static_cast<float>(tileSize), static_cast<float>(tileSize), 0.0f, 1.0f);
			shadowPass.SetScissorRect(tile.x, tile.y, tileSize, tileSize);
			gpu.ShadowBundleDraws.clear();
			gpu.ShadowBundleDraws.reserve(gpu.DrawItems.size());
			// Custom slot whose fn vertex moves the shadow or whose fn surface cuts holes into it, or 0 for the standard pipeline.
			auto shadowSlot = [&](const DrawItem& item) -> uint32_t {
				return item.Custom != 0 && gpu.FrameCustoms[item.Custom - 1].ShadowPipeline && customFrameGroup ? item.Custom : 0u;
			};
			for (size_t begin = 0; begin < gpu.DrawItems.size();) {
				const size_t mesh = KeyMesh(gpu.DrawItems[begin].Key);
				const bool casts = castsHere(gpu.DrawItems[begin]);
				const bool depthOnly = gpu.DrawItems[begin].DepthOnlyShadow;
				const uint32_t slot = shadowSlot(gpu.DrawItems[begin]);
				const uint32_t materialSlot = KeyTextureSlot(gpu.DrawItems[begin].Key);
				size_t end = begin + 1;
				while (end < gpu.DrawItems.size() && KeyMesh(gpu.DrawItems[end].Key) == mesh
					&& castsHere(gpu.DrawItems[end]) == casts && gpu.DrawItems[end].DepthOnlyShadow == depthOnly
					&& (depthOnly || (shadowSlot(gpu.DrawItems[end]) == slot
						&& KeyTextureSlot(gpu.DrawItems[end].Key) == materialSlot
						&& (gpu.DrawItems[end].Custom == 0) == (gpu.DrawItems[begin].Custom == 0)))) {
					++end;
				}
				const auto& buffers = *gpu.FrameMeshes[mesh];
				if (casts && buffers.Vertices && buffers.Indices) {
					auto pipeline = gpu.ShadowPipeline.Get();
					auto group = standardGroup.Get();
					WGPUBindGroup material = nullptr;
					if (depthOnly) {
						pipeline = gpu.DepthShadowPipeline.Get();
					}
					else if (slot != 0) {
						pipeline = gpu.FrameCustoms[slot - 1].ShadowPipeline.Get();
						group = gpu.FrameCustoms[slot - 1].Program->Description.CutsOut
							? gpu.GetCutoutShadowFrameGroup(device, cutoutGroup).Get() : customFrameGroup.Get();
						material = gpu.FrameCustoms[slot - 1].Group.Get();
					}
					else {
						material = gpu.DrawItems[begin].Custom != 0 ? fallbackShadowGroup.Get() : gpu.FrameTextures[materialSlot].Group.Get();
					}
					gpu.ShadowBundleDraws.push_back({ pipeline, group, material,
						buffers.Vertices.Get(), buffers.Indices.Get(), buffers.IndexCount,
						static_cast<uint32_t>(end - begin), static_cast<uint32_t>(begin), buffers.FirstIndex });
					++m_DrawCalls;
					m_GeometryTotals.AddShadowMesh(buffers.IndexCount, static_cast<uint32_t>(end - begin));
				}
				begin = end;
			}
			bundle.Submit(device, shadowPass, { gpu.InstanceBuffer.Get(), wgpu::TextureFormat::Undefined, k_ShadowFormat, 1 },
				gpu.ShadowBundleDraws, Time::GetFrameCount());
		};

		if (sunCount && !reuseShadows) {
			FUNKE_PROFILE_SCOPE("Renderer3D.Shadows");
			for (size_t i = 0; i < sunCount; ++i) {
				const glm::mat4& lightMatrix = cascades.Cascades[i].ViewProjection;
				queue.WriteBuffer(gpu.ShadowUniformBuffers[i], 0, glm::value_ptr(lightMatrix), sizeof(glm::mat4));
				// Custom shadow vertex stages read the light matrix from their frame block.
				if (i > 0 && customShadows && gpu.CascadeFrameBuffers[i]) {
					FrameUniforms cascadeFrame = frame;
					cascadeFrame.LightViewProjection = lightMatrix;
					queue.WriteBuffer(gpu.CascadeFrameBuffers[i], 0, &cascadeFrame, sizeof(cascadeFrame));
				}
			}
			wgpu::RenderPassDepthStencilAttachment shadowDepth{};
			shadowDepth.view = shadowView;
			shadowDepth.depthLoadOp = wgpu::LoadOp::Clear;
			shadowDepth.depthClearValue = 1.0f;
			shadowDepth.depthStoreOp = wgpu::StoreOp::Store;

			wgpu::RenderPassDescriptor shadowPassDesc{};
			shadowPassDesc.label = "renderer3d-shadows";
			shadowPassDesc.depthStencilAttachment = &shadowDepth;

			// Full map, not the cached viewport: the shadow map has its own resolution.
			GpuPassTrace passTrace(encoder, shadowPassDesc);
			wgpu::RenderPassEncoder shadowPass = encoder.BeginRenderPass(&shadowPassDesc);
			for (size_t cascade = 0; cascade < gpu.ShadowDrawBundles.size(); ++cascade) {
				if (cascade >= sunCount) {
					gpu.ShadowDrawBundles[cascade].Reset();
					continue;
				}
				// Each cascade owns one tile of the atlas and draws only the casters that reach its volume.
				const uint8_t cascadeBit = static_cast<uint8_t>(1u << cascade);
				drawShadowView(shadowPass, gpu.ShadowDrawBundles[cascade],
					Lighting3D::GetShadowAtlasTileOrigin(shadowAtlas, static_cast<int>(cascade)), shadowAtlas.TileSize,
					gpu.ShadowBindGroups[cascade], gpu.CustomShadowFrameGroups[cascade], cascade,
					[&](const DrawItem& item) { return KeyCastsShadow(item.Key) && (item.Cascades & cascadeBit) != 0; });
			}
			shadowPass.End();
			passTrace.Resolve();
		}

		if (localShadowPass && !reuseShadows) {
			FUNKE_PROFILE_SCOPE("Renderer3D.LocalShadows");
			for (size_t tile = 0; tile < localTileCount; ++tile) {
				queue.WriteBuffer(gpu.LocalShadowUniformBuffers[tile], 0, glm::value_ptr(localTileMatrices[tile]), sizeof(glm::mat4));
				if (customShadows && gpu.LocalFrameBuffers[tile]) {
					FrameUniforms tileFrame = frame;
					tileFrame.LightViewProjection = localTileMatrices[tile];
					queue.WriteBuffer(gpu.LocalFrameBuffers[tile], 0, &tileFrame, sizeof(tileFrame));
				}
			}
			wgpu::RenderPassDepthStencilAttachment localDepth{};
			localDepth.view = localShadowView;
			localDepth.depthLoadOp = wgpu::LoadOp::Clear;
			localDepth.depthClearValue = 1.0f;
			localDepth.depthStoreOp = wgpu::StoreOp::Store;
			wgpu::RenderPassDescriptor localPassDesc{};
			localPassDesc.label = "renderer3d-local-shadows";
			localPassDesc.depthStencilAttachment = &localDepth;
			GpuPassTrace localTrace(encoder, localPassDesc);
			wgpu::RenderPassEncoder localPass = encoder.BeginRenderPass(&localPassDesc);
			for (size_t tile = 0; tile < gpu.LocalShadowDrawBundles.size(); ++tile) {
				if (tile >= localTileCount) {
					gpu.LocalShadowDrawBundles[tile].Reset();
					continue;
				}
				const uint8_t tileBit = static_cast<uint8_t>(1u << tile);
				drawShadowView(localPass, gpu.LocalShadowDrawBundles[tile],
					Lighting3D::GetShadowAtlasTileOrigin(localAtlas, static_cast<int>(tile)), localAtlas.TileSize,
					gpu.LocalShadowBindGroups[tile], gpu.LocalCustomShadowFrameGroups[tile],
					Lighting3D::k_MaxShadowCascades + tile,
					[&](const DrawItem& item) { return (item.LocalTiles & tileBit) != 0; });
			}
			localPass.End();
			localTrace.Resolve();
		}
		if (!sharedShadows) gpu.PreviousShadows.Valid = shadowAction != GpuState::ShadowAction::Render;
		if (mirror) {
			gpu.ReflectionShadows.Valid = true;
			gpu.ReflectionShadows.SunCount = sunCount;
			gpu.ReflectionShadows.LocalTiles = localShadowTiles;
			for (size_t i = 0; i < sunCount; ++i) gpu.ReflectionShadows.Sun[i] = cascades.Cascades[i].ViewProjection;
			for (size_t i = 0; i < localShadowTiles; ++i) gpu.ReflectionShadows.Local[i] = localTileMatrices[i];
		}

		if (probeCapture) {
			m_DrawCalls += gpu.EncodeLightProbeFaces(device, encoder, frame, frameGroup, depthView, transparentBegin, *probeCapture);
			gpu.MeshSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
			return;
		}

		const bool clearOwnDepth = !target.HasDepth && m_OwnDepthNeedsClear;
		wgpu::RenderPassColorAttachment colorAttachment{};
		colorAttachment.view = target.ColorView;
		colorAttachment.loadOp = wgpu::LoadOp::Load;
		colorAttachment.storeOp = wgpu::StoreOp::Store;
		colorAttachment.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDepthStencilAttachment depthAttachment{};
		depthAttachment.view = depthView;
		depthAttachment.depthLoadOp = clearOwnDepth ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
		depthAttachment.depthClearValue = 1.0f;
		depthAttachment.depthStoreOp = wgpu::StoreOp::Store;
		depthAttachment.stencilLoadOp = clearOwnDepth ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
		depthAttachment.stencilStoreOp = wgpu::StoreOp::Store;

		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = mirror && mirror->LinearOutput ? "renderer3d-probe-meshes" : mirror ? "renderer3d-reflection-meshes" : "renderer3d-meshes";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAttachment;
		passDesc.depthStencilAttachment = &depthAttachment;
		std::optional<GpuPassTrace> passTrace;
		wgpu::RenderPassEncoder pass;
		if (!queued) {
			passTrace.emplace(encoder, passDesc);
			pass = encoder.BeginRenderPass(&passDesc);
			WebGPUBackend::ApplyCachedViewportToPass(pass);
		}
		uint32_t drawnInstances = 0;
		gpu.SsrDraws.clear();
		// Indirect light keeps the opaque result as its next history, so the blended surfaces draw after that capture.
		const bool indirectCapture = gpu.IndirectCapturePending != nullptr;
		// Perspective views into a target the colour can be captured from (MSAA, post-processing, editor views).
		const bool ssr = !mirror && !wireframe && m_Settings.ScreenSpaceReflections != ScreenSpaceReflectionsQualityLevel::Off
			&& view.Projection[2][3] == -1.0f && view.Projection[3][3] == 0.0f && gpu.SceneInputsReady
			&& (target.SampleCount > 1 || !target.IsSwapChain);
		if (wireframe) {
			pass.SetBindGroup(0, frameGroup);
			pass.SetVertexBuffer(1, gpu.InstanceBuffer);
			// One pipeline and no material group, so batches only split per mesh.
			pass.SetPipeline(wirePipeline);
			for (size_t begin = 0; begin < gpu.DrawItems.size();) {
				const size_t mesh = KeyMesh(gpu.DrawItems[begin].Key);
				const bool hidden = KeyHidden(gpu.DrawItems[begin].Key);
				size_t end = begin + 1;
				while (end < gpu.DrawItems.size() && KeyMesh(gpu.DrawItems[end].Key) == mesh && KeyHidden(gpu.DrawItems[end].Key) == hidden) {
					++end;
				}
				const auto& buffers = *gpu.FrameMeshes[mesh];
				if (!hidden && buffers.Vertices && buffers.WireIndices && buffers.WireIndexCount > 0) {
					pass.SetVertexBuffer(0, buffers.Vertices);
					pass.SetIndexBuffer(buffers.WireIndices, wgpu::IndexFormat::Uint32);
					pass.DrawIndexed(buffers.WireIndexCount, static_cast<uint32_t>(end - begin), 0, 0, static_cast<uint32_t>(begin));
					drawnInstances += static_cast<uint32_t>(end - begin);
					++m_DrawCalls;
				}
				begin = end;
			}
		}
		else {
			gpu.ColorBundleDraws.clear();
			gpu.TransparentDirectDraws.clear();
			gpu.OitDraws.clear();
			gpu.SceneInputDraws.clear();
			gpu.SceneInputWritesDepth = false;
			gpu.ReflectionDraws.clear();
			gpu.ColorBundleDraws.reserve(transparentBegin);
			gpu.TransparentDirectDraws.reserve(gpu.DrawItems.size() - transparentBegin);
			for (size_t begin = 0; begin < gpu.DrawItems.size();) {
				const uint64_t key = gpu.DrawItems[begin].Key;
				const uint32_t custom = gpu.DrawItems[begin].Custom;
				const size_t mesh = KeyMesh(key);
				const uint32_t slot = KeyTextureSlot(key);
				// Batches never straddle the opaque/sorted/weighted-blended boundaries: the pipeline switches there.
				const size_t rangeEnd = begin < transparentBegin ? transparentBegin : begin < oitBegin ? oitBegin : gpu.DrawItems.size();
				const bool oit = begin >= oitBegin;
				// Back faces of every instance before any front face would be wrong across objects: one instance per draw.
				const bool backFacesFirst = custom == 0 && begin >= transparentBegin && !oit && gpu.FrameTextures[slot].BackFacesFirst;
				size_t end = begin + 1;
				const bool hidden = KeyHidden(key);
				while (!backFacesFirst && end < rangeEnd && gpu.DrawItems[end].Custom == custom && KeyMesh(gpu.DrawItems[end].Key) == mesh
					&& gpu.DrawItems[end].Pass == gpu.DrawItems[begin].Pass && gpu.DrawItems[end].Reflection == gpu.DrawItems[begin].Reflection
					&& KeyTextureSlot(gpu.DrawItems[end].Key) == slot && KeyHidden(gpu.DrawItems[end].Key) == hidden) {
					++end;
				}
				if (hidden) {
					begin = end;
					continue;
				}
				drawnInstances += static_cast<uint32_t>(end - begin);
				wgpu::RenderPipeline itemPipeline;
				wgpu::BindGroup materialGroup;
				if (custom != 0) {
					const FrameCustom& frameCustom = gpu.FrameCustoms[custom - 1];
					itemPipeline = frameCustom.Pipeline;
					materialGroup = frameCustom.Group;
				}
				else {
					materialGroup = gpu.FrameTextures[slot].Group;
					if (oit) itemPipeline = gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount, true, gpu.FrameTextures[slot].DoubleSided, MeshPass::WeightedBlended);
					else if (begin >= transparentBegin && (backFacesFirst || !gpu.FrameTextures[slot].DoubleSided)) itemPipeline = transparentPipeline;
					else itemPipeline = gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount,
						begin >= transparentBegin, gpu.FrameTextures[slot].DoubleSided, gpu.DrawItems[begin].Pass);
				}
				const auto& buffers = *gpu.FrameMeshes[mesh];
				if (backFacesFirst && itemPipeline && materialGroup && buffers.Vertices && buffers.Indices) {
					wgpu::RenderPipeline backPipeline = gpu.GetMeshPipeline(device, target.ColorFormat, target.SampleCount, true, false, MeshPass::BackFaces);
					if (backPipeline) {
						gpu.TransparentDirectDraws.push_back({ backPipeline.Get(), frameGroup.Get(), materialGroup.Get(),
							buffers.Vertices.Get(), buffers.Indices.Get(), buffers.IndexCount,
							static_cast<uint32_t>(end - begin), static_cast<uint32_t>(begin), buffers.FirstIndex });
						++m_DrawCalls;
					}
				}
				if (itemPipeline && materialGroup && buffers.Vertices && buffers.Indices) {
					// @sceneInputs surfaces read what is drawn before them, so they go last, in a pass of their own.
					const bool readsScene = custom != 0 && begin >= transparentBegin && gpu.FrameCustoms[custom - 1].Program
						&& gpu.FrameCustoms[custom - 1].Program->Description.ReadsScene;
					// Opaque `@reflection` surfaces bind groups 2 and 3, which the recorded bundle does not.
					const bool readsReflection = custom != 0 && gpu.FrameCustoms[custom - 1].Program
						&& gpu.FrameCustoms[custom - 1].Program->Description.ReadsReflection && !gpu.FrameReflectionGroups.empty();
					if (readsScene && gpu.FrameCustoms[custom - 1].Program->Description.DepthWrite) gpu.SceneInputWritesDepth = true;
					auto& commands = readsScene ? gpu.SceneInputDraws : oit ? gpu.OitDraws
						: begin >= transparentBegin ? gpu.TransparentDirectDraws : readsReflection ? gpu.ReflectionDraws : gpu.ColorBundleDraws;
					commands.push_back({ itemPipeline.Get(), frameGroup.Get(), materialGroup.Get(),
						buffers.Vertices.Get(), buffers.Indices.Get(), buffers.IndexCount,
						static_cast<uint32_t>(end - begin), static_cast<uint32_t>(begin), buffers.FirstIndex,
						readsReflection ? gpu.FrameReflectionGroups[gpu.DrawItems[begin].Reflection].Get() : nullptr });
					++m_DrawCalls;
					// Batches can mix materials of one texture set: draw the runs of glossy instances.
					if (ssr && custom == 0 && begin < transparentBegin) {
						wgpu::RenderPipeline ssrPipeline;
						for (size_t run = begin; run < end;) {
							if (!GpuState::IsScreenSpaceReflectionCandidate(gpu.Instances[gpu.DrawItems[run].Instance])) {
								++run;
								continue;
							}
							size_t runEnd = run + 1;
							while (runEnd < end && GpuState::IsScreenSpaceReflectionCandidate(gpu.Instances[gpu.DrawItems[runEnd].Instance])) ++runEnd;
							if (!ssrPipeline) ssrPipeline = gpu.GetSsrPipeline(device, target.ColorFormat, target.SampleCount, gpu.FrameTextures[slot].DoubleSided);
							if (!ssrPipeline) break;
							gpu.SsrDraws.push_back({ ssrPipeline.Get(), frameGroup.Get(), materialGroup.Get(),
								buffers.Vertices.Get(), buffers.Indices.Get(), buffers.IndexCount,
								static_cast<uint32_t>(runEnd - run), static_cast<uint32_t>(run), buffers.FirstIndex });
							run = runEnd;
						}
					}
					m_GeometryTotals.AddMesh(buffers.IndexCount, buffers.VertexCount, static_cast<uint32_t>(end - begin));
				}
				begin = end;
			}
			const GpuState::BundlePassKey colorKey{ gpu.InstanceBuffer.Get(), target.ColorFormat, k_DepthFormat, target.SampleCount };
			const auto drawColor = [&gpu, device, colorKey, indirectCapture](const wgpu::RenderPassEncoder& pass) {
				gpu.ColorDrawBundle.Submit(device, pass, colorKey,
					gpu.ColorBundleDraws, Time::GetFrameCount());
				if (!gpu.FrameReflectionGroups.empty()) {
					pass.SetBindGroup(2, gpu.SceneInputDummyGroup);
					GpuState::EncodeBundleDraws(GpuState::DirectDrawEncoder{ pass.Get() }, colorKey, gpu.ReflectionDraws);
				}
				// ExecuteBundles resets bindings; a fresh encoder state binds every required resource again.
				// Transparent draws keep their existing far-to-near sequence after the opaque prefix. With weighted
				// blended surfaces they follow those in a pass of their own, below.
				if (!gpu.TransparentDirectDraws.empty() && gpu.OitDraws.empty() && gpu.SsrDraws.empty() && !indirectCapture) {
					GpuState::EncodeBundleDraws(GpuState::DirectDrawEncoder{ pass.Get() }, colorKey, gpu.TransparentDirectDraws);
				}
			};
			if (queued) queued->Add(passDesc.label.data, drawColor);
			else drawColor(pass);
		}
		if (!queued) {
			pass.End();
			passTrace->Resolve();
		}
		// Weighted blended surfaces: accumulate against the opaque depth and composite over the opaque result; the
		// sorted transparent surfaces then draw on top, as 3D particles do afterwards.
		// Screen-space reflections read the opaque result; the sorted transparent surfaces then follow in a pass of their own.
		const bool ssrDrawn = !gpu.SsrDraws.empty();
		if (ssrDrawn) {
			m_DrawCalls += gpu.DrawScreenSpaceReflections(device, encoder, target, depthView, view.Projection, m_Settings.ScreenSpaceReflections);
		}
		if (indirectCapture && gpu.CaptureIndirectHistory(device, encoder, target)) ++m_DrawCalls;
		if (!gpu.OitDraws.empty() || ssrDrawn || indirectCapture) {
			FUNKE_PROFILE_SCOPE("Renderer3D.WeightedBlended");
			if (const WeightedBlendedOit::Targets* oit = gpu.OitDraws.empty() ? nullptr
				: gpu.Oit.Acquire(device, target.Width, target.Height, target.SampleCount)) {
				wgpu::RenderPassColorAttachment oitColors[2];
				gpu.Oit.FillAttachments(*oit, oitColors);
				if (queued) queued->Flush();
				wgpu::RenderPassDepthStencilAttachment oitDepth = depthAttachment;
				oitDepth.depthLoadOp = wgpu::LoadOp::Load;
				oitDepth.stencilLoadOp = wgpu::LoadOp::Load;
				wgpu::RenderPassDescriptor oitDesc{};
				oitDesc.label = "renderer3d-oit-accumulate";
				oitDesc.colorAttachmentCount = 2;
				oitDesc.colorAttachments = oitColors;
				oitDesc.depthStencilAttachment = &oitDepth;
				GpuPassTrace oitTrace(encoder, oitDesc);
				wgpu::RenderPassEncoder oitPass = encoder.BeginRenderPass(&oitDesc);
				WebGPUBackend::ApplyCachedViewportToPass(oitPass);
				GpuState::EncodeBundleDraws(GpuState::DirectDrawEncoder{ oitPass.Get() },
					{ gpu.InstanceBuffer.Get(), WeightedBlendedOit::k_AccumFormat, k_DepthFormat, target.SampleCount }, gpu.OitDraws);
				oitPass.End();
				oitTrace.Resolve();
				gpu.Oit.Composite(device, encoder, *oit, target.ColorView, target.ColorFormat, target.SampleCount);
				m_DrawCalls += 1;
			}
			FUNKE_PROFILE_VALUE("Renderer3D.OitTargetBytes", float(gpu.Oit.GetTargetBytes()));
			const auto drawSorted = [&gpu, format = target.ColorFormat, samples = target.SampleCount](const wgpu::RenderPassEncoder& pass) {
				if (!gpu.FrameReflectionGroups.empty()) pass.SetBindGroup(2, gpu.SceneInputDummyGroup);
				GpuState::EncodeBundleDraws(GpuState::DirectDrawEncoder{ pass.Get() },
					{ gpu.InstanceBuffer.Get(), format, k_DepthFormat, samples }, gpu.TransparentDirectDraws);
			};
			if (!gpu.TransparentDirectDraws.empty() && queued) queued->Add("renderer3d-meshes-sorted-transparent", drawSorted);
			else if (!gpu.TransparentDirectDraws.empty()) {
				wgpu::RenderPassDepthStencilAttachment sortedDepth = depthAttachment;
				sortedDepth.depthLoadOp = wgpu::LoadOp::Load;
				sortedDepth.stencilLoadOp = wgpu::LoadOp::Load;
				wgpu::RenderPassDescriptor sortedDesc{};
				sortedDesc.label = "renderer3d-meshes-sorted-transparent";
				sortedDesc.colorAttachmentCount = 1;
				sortedDesc.colorAttachments = &colorAttachment;
				sortedDesc.depthStencilAttachment = &sortedDepth;
				GpuPassTrace sortedTrace(encoder, sortedDesc);
				wgpu::RenderPassEncoder sortedPass = encoder.BeginRenderPass(&sortedDesc);
				WebGPUBackend::ApplyCachedViewportToPass(sortedPass);
				drawSorted(sortedPass);
				sortedPass.End();
				sortedTrace.Resolve();
			}
		}
		if (!wireframe && !gpu.SceneInputDraws.empty()) {
			m_DrawCalls += gpu.DrawSceneInputs(device, encoder, target, depthView, view.Projection * view.RelativeView(origin));
		}
		// These read or draw into the target in passes of their own.
		if (queued && (hasOutline || surfacePick || (!mirror && m_PostProcess->Fog.Wanted))) queued->Flush();
		if (!mirror && !wireframe) TraceVolumetricFog(view, { frame, frameGroup, target });
		if (hasOutline) m_DrawCalls += gpu.DrawOutline(device, encoder, target, depthView, frameGroup, *view.Outline);
		m_RenderedMeshes += drawnInstances;
		if (!target.HasDepth) m_OwnDepthNeedsClear = false;

		gpu.MeshSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
		if (target.IsSwapChain) {
			WebGPUBackend::MarkSwapChainRendered();
		}
		if (surfacePick) RecordSurfacePick({ target.Width, target.Height, frame, frameGroup, view });
	}

	bool Renderer3D::GpuState::OutlineResources::Prepare(wgpu::Device device, const WebGPUBackend::CurrentTargetInfo& target) {
		if (!Composite || Format != target.ColorFormat || Samples != target.SampleCount) {
			*this = {};
			static constexpr const char* k_Shader = R"WGSL(
@group(0) @binding(0) var mask: texture_2d<f32>;

@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	return vec4<f32>(uv * 2.0 - vec2<f32>(1.0), 0.0, 1.0);
}

fn coverage(p: vec2<i32>) -> f32 {
	let limit = vec2<i32>(textureDimensions(mask)) - vec2<i32>(1);
	return textureLoad(mask, clamp(p, vec2<i32>(0), limit), 0).r;
}

@fragment
fn fs_main(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let p = vec2<i32>(position.xy);
	let center = coverage(p);
	if (center >= 1.0) { discard; }
	var edge = 0.0;
	for (var y = -1; y <= 1; y++) {
		for (var x = -1; x <= 1; x++) {
			let weight = select(1.0, 0.4142, x != 0 && y != 0);
			edge = max(edge, coverage(p + vec2<i32>(x, y)) * weight);
		}
	}
	return vec4<f32>(edge - center);
}
)WGSL";
			wgpu::ShaderSourceWGSL source{};
			source.code = k_Shader;
			wgpu::ShaderModuleDescriptor moduleDesc{};
			moduleDesc.nextInChain = &source;
			moduleDesc.label = "renderer3d-outline";
			const auto module = device.CreateShaderModule(&moduleDesc);
			if (!WebGPUBackend::ShaderModuleCompiled(module)) return false;

			wgpu::BlendState blend{};
			blend.color = { wgpu::BlendOperation::Add, wgpu::BlendFactor::Constant, wgpu::BlendFactor::OneMinusSrcAlpha };
			wgpu::ColorTargetState color{};
			color.format = target.ColorFormat;
			color.writeMask = wgpu::ColorWriteMask::Red | wgpu::ColorWriteMask::Green | wgpu::ColorWriteMask::Blue;
			color.blend = &blend;
			wgpu::FragmentState fragment{};
			fragment.module = module;
			fragment.entryPoint = "fs_main";
			fragment.targetCount = 1;
			fragment.targets = &color;
			wgpu::RenderPipelineDescriptor pipeline{};
			pipeline.label = "renderer3d-outline";
			pipeline.vertex.module = module;
			pipeline.vertex.entryPoint = "vs_main";
			pipeline.fragment = &fragment;
			pipeline.multisample.count = target.SampleCount;
			Composite = device.CreateRenderPipeline(&pipeline);
			++g_PipelineCreations;
			if (!Composite) return false;
			Format = target.ColorFormat;
			Samples = target.SampleCount;
		}
		if (Group && Width == target.Width && Height == target.Height) return true;
		Group = nullptr;
		auto create = [&](uint32_t samples) {
			wgpu::TextureDescriptor desc{};
			desc.label = "renderer3d-outline-mask";
			desc.size = { target.Width, target.Height, 1 };
			desc.format = wgpu::TextureFormat::R8Unorm;
			desc.sampleCount = samples;
			desc.usage = wgpu::TextureUsage::RenderAttachment;
			if (samples == 1) desc.usage |= wgpu::TextureUsage::TextureBinding;
			auto texture = device.CreateTexture(&desc);
			return texture ? texture.CreateView() : wgpu::TextureView{};
		};
		Mask = create(Samples);
		if (Samples > 1) Resolve = create(1);
		if (!Mask || (Samples > 1 && !Resolve)) return false;
		wgpu::BindGroupEntry entry{};
		entry.binding = 0;
		entry.textureView = Resolve ? Resolve : Mask;
		wgpu::BindGroupDescriptor desc{};
		desc.layout = Composite.GetBindGroupLayout(0);
		desc.entries = &entry;
		desc.entryCount = 1;
		Group = device.CreateBindGroup(&desc);
		Width = target.Width;
		Height = target.Height;
		return static_cast<bool>(Group);
	}

	uint32_t Renderer3D::GpuState::DrawOutline(wgpu::Device device, wgpu::CommandEncoder encoder, const WebGPUBackend::CurrentTargetInfo& target,
		wgpu::TextureView depthView, wgpu::BindGroup frameGroup, const MeshOutline3D& selection) {
		if (!Outline.Prepare(device, target)) return 0;
		// Replay the sorted instances against scene depth so LOD, skinning and material cutouts match the color pass.
		wgpu::RenderPassColorAttachment color{};
		color.view = Outline.Mask;
		color.resolveTarget = Outline.Resolve;
		color.loadOp = wgpu::LoadOp::Clear;
		color.clearValue = { 0, 0, 0, 0 };
		color.storeOp = Outline.Resolve ? wgpu::StoreOp::Discard : wgpu::StoreOp::Store;
		color.depthSlice = wgpu::kDepthSliceUndefined;
		wgpu::RenderPassDepthStencilAttachment depth{};
		depth.view = depthView;
		// Ignored without a clear, but browsers reject the non-finite default.
		depth.depthClearValue = 1.0f;
		depth.depthReadOnly = true;
		depth.stencilReadOnly = true;
		wgpu::RenderPassDescriptor desc{};
		desc.label = "renderer3d-outline-mask";
		desc.colorAttachmentCount = 1;
		desc.colorAttachments = &color;
		desc.depthStencilAttachment = &depth;
		auto pass = encoder.BeginRenderPass(&desc);
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		pass.SetBindGroup(0, frameGroup);
		if (SceneInputDummyGroup) pass.SetBindGroup(2, SceneInputDummyGroup);
		if (ReflectionDummyGroup) pass.SetBindGroup(3, ReflectionDummyGroup);
		pass.SetVertexBuffer(1, InstanceBuffer);
		uint32_t draws = 0;
		for (size_t i = 0; i < DrawItems.size(); ++i) {
			const auto& item = DrawItems[i];
			if (!item.Outlined || KeyHidden(item.Key)) continue;
			const auto& buffers = *FrameMeshes[KeyMesh(item.Key)];
			if (!buffers.Vertices || !buffers.Indices) continue;
			wgpu::RenderPipeline pipeline;
			wgpu::BindGroup group;
			if (item.Custom != 0) {
				const auto& custom = FrameCustoms[item.Custom - 1];
				if (!custom.Program || !custom.Group) continue;
				pipeline = GetCustomPipeline(wgpu::TextureFormat::R8Unorm, target.SampleCount, *custom.Program, true);
				group = custom.Group;
			}
			else {
				const auto& material = FrameTextures[KeyTextureSlot(item.Key)];
				pipeline = GetMeshPipeline(device, wgpu::TextureFormat::R8Unorm, target.SampleCount, false,
					material.DoubleSided || material.BackFacesFirst, MeshPass::Outline);
				group = material.Group;
			}
			if (!pipeline || !group) continue;
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(1, group);
			pass.SetVertexBuffer(0, buffers.Vertices);
			pass.SetIndexBuffer(buffers.Indices, wgpu::IndexFormat::Uint32);
			pass.DrawIndexed(buffers.IndexCount, 1, buffers.FirstIndex, 0, static_cast<uint32_t>(i));
			++draws;
		}
		pass.End();
		if (!draws) return 0;

		color.view = target.ColorView;
		color.resolveTarget = nullptr;
		color.loadOp = wgpu::LoadOp::Load;
		color.storeOp = wgpu::StoreOp::Store;
		desc.label = "renderer3d-outline-composite";
		desc.depthStencilAttachment = nullptr;
		auto composite = encoder.BeginRenderPass(&desc);
		WebGPUBackend::ApplyCachedViewportToPass(composite);
		composite.SetPipeline(Outline.Composite);
		composite.SetBindGroup(0, Outline.Group);
		const wgpu::Color tint{ selection.Tint.r, selection.Tint.g, selection.Tint.b, 1.0 };
		composite.SetBlendConstant(&tint);
		composite.Draw(3);
		composite.End();
		return draws + 1;
	}

	void Renderer3D::RecordSurfacePick(const SurfacePickFrame& source) {
		GpuState& gpu = *m_Gpu;
		SurfacePick3D& pick = *m_SurfacePick;
		const glm::vec3 origin = source.View.RenderOrigin();
		const glm::mat4 viewProjection = source.View.Projection * source.View.RelativeView(origin);
		const glm::mat4 pixel = pick.PreparePixel(source.TargetWidth, source.TargetHeight);
		const glm::mat4 inverseViewProjection = glm::inverse(viewProjection);

		// Draw-list position of every candidate instance (the instance buffer follows DrawItems' order).
		struct PickDraw { size_t Item; const GpuState::PickCandidate* Candidate; bool OnRay; };
		std::vector<PickDraw> draws;
		std::unordered_map<uint32_t, const GpuState::PickCandidate*> byInstance;
		for (const auto& candidate : gpu.PickCandidates) byInstance.emplace(candidate.Instance, &candidate);
		for (size_t i = 0; i < gpu.DrawItems.size() && !byInstance.empty(); ++i) {
			const DrawItem& item = gpu.DrawItems[i];
			const auto found = byInstance.find(item.Instance);
			if (found == byInstance.end() || item.Custom == 0 || KeyHidden(item.Key)) continue;
			const FrameCustom& custom = gpu.FrameCustoms[item.Custom - 1];
			// A shader that failed to compile draws as the fallback, which has no fn vertex.
			if (!custom.Program || !custom.Group || !custom.Program->Description.HasVertexFunction) continue;
			draws.push_back({ i, found->second, false });
		}
		if (draws.empty()) {
			pick.CompleteWithoutDraws();
			return;
		}
		const bool truncated = draws.size() > SurfacePick3D::k_MaxDraws;
		if (truncated) {
			// Meshes whose declared envelope the ray crosses go first; without @displacement the envelope is unknown.
			const glm::vec4 nearPoint = inverseViewProjection * glm::vec4(pick.GetNdc(), 0.0f, 1.0f);
			const glm::vec4 farPoint = inverseViewProjection * glm::vec4(pick.GetNdc(), 1.0f, 1.0f);
			const glm::vec3 rayOrigin = glm::vec3(nearPoint) / nearPoint.w;
			const glm::vec3 rayDirection = glm::vec3(farPoint) / farPoint.w - rayOrigin;
			for (PickDraw& draw : draws) {
				float t = 0.0f;
				draw.OnRay = EntityPicker3D::IntersectRayBox(rayOrigin - draw.Candidate->Center, rayDirection, draw.Candidate->Extent, t);
			}
			std::stable_partition(draws.begin(), draws.end(), [](const PickDraw& draw) { return draw.OnRay; });
			draws.resize(SurfacePick3D::k_MaxDraws);
		}

		// Evict between requests, never while a single pick needs all its candidates.
		if (!pick.WaitingForPipeline() && gpu.CustomPickPipelines.size() > 32) gpu.CustomPickPipelines.clear();
#if defined(FNK_PLATFORM_WEB)
		bool pending = false;
		for (const PickDraw& draw : draws) {
			const auto& program = *gpu.FrameCustoms[gpu.DrawItems[draw.Item].Custom - 1].Program;
			if (gpu.GetCustomPickPipeline(program)) continue;
			if (gpu.CustomPickPipelines.contains(program.Id)) {
				pick.Fail();
				return;
			}
			pending = true;
		}
		if (pending) {
			pick.AwaitPipeline();
			return;
		}
#endif

		wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::Queue queue = WebGPUBackend::GetQueue();
		// The view's passes must run before the shared frame block takes the pixel's projection.
		WebGPUBackend::FlushCommands();
		FrameUniforms frame = source.Frame;
		frame.ViewProjection = pixel * frame.ViewProjection;
		frame.AmbientOcclusion = glm::vec4(0.0f);
		frame.IndirectDiffuse = glm::vec4(0.0f);
		queue.WriteBuffer(gpu.FrameUniformBuffer, 0, &frame, sizeof(frame));
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		wgpu::RenderPassEncoder pass = pick.Begin(device, encoder);
		if (!pass) {
			pick.CompleteWithoutDraws();
			return;
		}
		std::vector<EntityHandle> entities;
		entities.reserve(draws.size());
		pass.SetBindGroup(0, source.FrameGroup);
		if (gpu.SceneInputDummyGroup) pass.SetBindGroup(2, gpu.SceneInputDummyGroup);
		if (gpu.ReflectionDummyGroup) pass.SetBindGroup(3, gpu.ReflectionDummyGroup);
		pass.SetVertexBuffer(1, gpu.InstanceBuffer);
		for (const PickDraw& draw : draws) {
			const DrawItem& item = gpu.DrawItems[draw.Item];
			const FrameCustom& custom = gpu.FrameCustoms[item.Custom - 1];
			const auto& buffers = *gpu.FrameMeshes[KeyMesh(item.Key)];
			wgpu::RenderPipeline pipeline = gpu.GetCustomPickPipeline(*custom.Program);
			const uint32_t texel = static_cast<uint32_t>(entities.size());
			entities.push_back(draw.Candidate->Entity);
			if (!pipeline || !buffers.Vertices || !buffers.Indices) continue;
			pass.SetViewport(static_cast<float>(texel), 0.0f, 1.0f, 1.0f, 0.0f, 1.0f);
			pass.SetScissorRect(texel, 0, 1, 1);
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(1, custom.Group);
			pass.SetVertexBuffer(0, buffers.Vertices);
			pass.SetIndexBuffer(buffers.Indices, wgpu::IndexFormat::Uint32);
			pass.DrawIndexed(buffers.IndexCount, 1, buffers.FirstIndex, 0, static_cast<uint32_t>(draw.Item));
			++m_DrawCalls;
		}
		pick.End(device, encoder, pass, std::move(entities), truncated, inverseViewProjection, origin, WebGPUBackend::GetFrameSubmitSerial());
		WebGPUBackend::FlushCommands();
		pick.OnSubmitted(WebGPUBackend::GetFrameSubmitSerial());
	}

	void Renderer3D::RequestSurfacePick(const Scene& scene, const glm::vec2& ndc) {
		if (!m_SurfacePick) m_SurfacePick = std::make_unique<SurfacePick3D>();
		m_SurfacePick->Arm(scene, ndc);
	}

	SurfacePickStatus Renderer3D::PollSurfacePick(SurfacePickResult& outResult) {
		return m_SurfacePick ? m_SurfacePick->Poll(outResult) : SurfacePickStatus::None;
	}

	void Renderer3D::CancelSurfacePick() {
		if (m_SurfacePick) m_SurfacePick->Cancel();
	}
} // namespace Funke
