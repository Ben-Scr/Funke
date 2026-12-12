#include "pch.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "Graphics/Renderer2D.hpp"

#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Graphics/TerrainRenderer2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Collections/Viewport.hpp"
#include "Core/Log.hpp"
#include "Core/Window.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/CustomShaderGpu.hpp"
#include "Graphics/CustomSpriteDrawer.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/Mesh2DRenderer.hpp"
#include "Graphics/DynamicRenderData.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/ParticleQualityPolicy.hpp"
#include "Graphics/StaticRenderData.hpp"
#include "Graphics/SpriteQuad.hpp"
#include "Graphics/SpriteResources.hpp"
#include "Graphics/SpriteDrawBundle.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Math/Trigonometry.hpp"
#include "Scene/Scene.hpp"
#include "Profiling/Profiler.hpp"
#include "Jobs/JobSystem.hpp"
#include "Jobs/ParallelFor.hpp"
#ifdef FUNKE_PROFILER_ENABLED
#include "Profiling/GpuTimer.hpp"
#endif

#include <webgpu/webgpu_cpp.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory_resource>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Renderer2D: persistent instance VBO (geometric growth), persistent UBO (64B viewProj), bind groups cached by texture pool ID
// and evicted via TextureManager::DestroyListener BEFORE GPU teardown; render pass uses LoadOp::Load to preserve prior Clear results.

namespace Funke {

	namespace {
		using WebGPUSpriteResources::SpriteInstance;

		// Per-frame CPU scratch (persistent so the heap doesn't churn).
		std::vector<Instance44>     g_InstancesScratch;
		std::vector<TextureHandle>  g_TexturesScratch;
		std::vector<Instance44>     g_CombinedInstancesScratch;
		std::vector<TextureHandle>  g_CombinedTexturesScratch;
		std::vector<SpriteInstance> g_GpuInstanceScratch;
		std::vector<SpriteDrawBundle::Draw> g_SpriteDraws;
		std::array<SpriteDrawBundle, 16> g_SpriteDrawBundles;
		size_t g_SpriteDrawBundleIndex = 0;

		void ClearSpriteDrawBundles() {
			g_SpriteDraws.clear();
			for (auto& bundle : g_SpriteDrawBundles) bundle.Reset();
			g_SpriteDrawBundleIndex = 0;
		}
		std::vector<size_t>         g_SortIndexScratch;
		std::vector<std::pair<uint32_t, Renderer2D::InstanceContributor>> g_InstanceContributors;
		uint32_t g_NextInstanceContributorToken = 1;
		std::vector<std::pair<uint32_t, Renderer2D::SceneEffect>> g_SceneEffects;
		uint32_t g_NextSceneEffectToken = 1;

		struct StaticSpriteEntry {
			EntityHandle Entity = entt::null;
			AABB Bounds{};
			uint32_t DrawIndex = 0;
		};

		struct StaticSpriteGrid {
			uint64_t Version = 0;
			float CellSize = 512.0f;
			std::vector<StaticSpriteEntry> Entries;
			std::unordered_map<uint32_t, uint32_t> DrawIndices;
			std::unordered_map<uint64_t, std::vector<uint32_t>> Cells;
			std::vector<uint32_t> OverflowEntries;
			std::vector<uint32_t> QueryMarks;
			uint32_t QueryStamp = 1;
		};

		std::unordered_map<const Scene*, StaticSpriteGrid> g_StaticSpriteGrids;

		// Persistent GPU resources — survive across RenderSceneWithVP calls
		// inside a frame and across frames. Reset on Shutdown.
		wgpu::Buffer g_InstanceBuffer;
		uint32_t     g_InstanceBufferCapacity = 0;  // measured in SpriteInstance units

		wgpu::Buffer g_UniformBuffer;
		uint64_t g_InstanceSubmitSerial = UINT64_MAX;

		// Bind groups are immutable in WebGPU — cache sampler+view alongside the group so SetFilter/hot-reload can detect staleness and rebuild.
		struct BindGroupKey {
			uint64_t TexturePoolId = 0;
			uint64_t MaskPoolId = 0;

			bool operator==(const BindGroupKey& other) const {
				return TexturePoolId == other.TexturePoolId
					&& MaskPoolId == other.MaskPoolId;
			}
		};

		struct BindGroupKeyHash {
			size_t operator()(const BindGroupKey& key) const noexcept {
				const uint64_t mixed = key.TexturePoolId
					^ (key.MaskPoolId + 0x9e3779b97f4a7c15ull
						+ (key.TexturePoolId << 6)
						+ (key.TexturePoolId >> 2));
				return static_cast<size_t>(mixed);
			}
		};

		struct CachedBindGroup {
			wgpu::BindGroup     Group;
			wgpu::Sampler       Sampler;
			wgpu::TextureView   View;
			wgpu::Sampler       MaskSampler;
			wgpu::TextureView   MaskView;
		};
		std::unordered_map<BindGroupKey, CachedBindGroup, BindGroupKeyHash> g_BindGroupCache;

		// Token returned from TextureManager::AddDestroyListener so
		// Shutdown can unregister cleanly. 0 = no listener installed.
		uint32_t g_TextureDestroyListenerToken = 0;

		// Sprites drawn through a material's Sprite2D shader.
		std::unique_ptr<CustomSpriteDrawer> g_CustomSprites;

		void OnSpriteRendererDestroyed(entt::registry& registry, EntityHandle entity) {
			if (registry.all_of<DynamicRenderData>(entity)) {
				registry.remove<DynamicRenderData>(entity);
			}
		}

		std::unordered_set<entt::registry*> g_DynamicRenderDataObservedRegistries;

		// alignas(64)+pad keeps each slot on its own cache line, preventing false sharing across workers.
		struct alignas(64) WorkerCollectScratch {
			std::vector<Instance44> Instances;
			char Padding[64];
		};
		constexpr size_t k_MaxWorkers = 64;
		// k_CallerSlot: Job::Wait() work-steals so the render thread (GetWorkerIndex()==-1) runs chunks inline
		// concurrently with real workers — it MUST use its own slot or it races worker 0's vector (heap corruption).
		constexpr size_t k_CallerSlot = k_MaxWorkers;
		std::array<WorkerCollectScratch, k_MaxWorkers + 1> g_WorkerScratch;

		constexpr size_t k_ParallelCollectMinCandidates = 4096;

		// Persistent candidate list filled by the serial pre-pass below.
		// (entity, drawIndex) tuples so the parallel pass doesn't have to
		// re-iterate the EnTT group or recompute the static-grid override.
		struct DynamicCandidate {
			EntityHandle Entity;
			uint32_t     DrawIndex;
		};
		std::vector<DynamicCandidate> g_DynamicCandidates;

		bool Vec2ExactEqual(const Vec2& a, const Vec2& b) {
			return a.x == b.x && a.y == b.y;
		}

		AABB CreateQuadAABB(const Vec2& position, const Vec2& scale, float rotation) {
			// A negative scale mirrors the quad; its bounds stay the same.
			const Vec2 halfExtents{ std::abs(scale.x) * 0.5f, std::abs(scale.y) * 0.5f };
			if (rotation == 0.0f) {
				return { position - halfExtents, position + halfExtents };
			}
			if (AABB::IsAxisAligned(rotation)) {
				return AABB::Create(position, halfExtents);
			}
			return AABB::Create(position, halfExtents, Degrees(rotation));
		}

		// Re-resolves the slice geometry when the sprite's inputs changed, and the quad and its bounds when either
		// they or the transform did.
		template <typename Cache>
		const AABB& RefreshSpriteCache(Cache& cache,
			const Transform2DComponent& transform,
			const SpriteRendererComponent& sprite)
		{
			const uint64_t key = ComputeSpriteGeometryKey(sprite);
			const bool geometryChanged = cache.GeometryKey != key;
			if (geometryChanged) {
				cache.Geometry = ResolveSpriteGeometry(sprite);
				cache.GeometryKey = key;
			}
			if (geometryChanged
				|| !cache.Valid
				|| !Vec2ExactEqual(cache.CachedPosition, transform.Position)
				|| !Vec2ExactEqual(cache.CachedScale, transform.Scale)
				|| cache.CachedRotation != transform.Rotation) {
				cache.Quad = PlaceSpriteQuad(transform, cache.Geometry);
				cache.CachedAABB = CreateQuadAABB(cache.Quad.Center, cache.Quad.Size, transform.Rotation);
				cache.CachedPosition = transform.Position;
				cache.CachedScale = transform.Scale;
				cache.CachedRotation = transform.Rotation;
				cache.Valid = true;
			}
			return cache.CachedAABB;
		}

		template <typename Cache>
		void EmitSpriteInstance(std::vector<Instance44>& outInstances,
			const Transform2DComponent& transform,
			const SpriteRendererComponent& sprite,
			const Cache& cache,
			uint32_t drawIndex)
		{
			outInstances.emplace_back(
				cache.Quad.Center,
				cache.Quad.Size,
				transform.Rotation,
				sprite.Color,
				sprite.TextureHandle,
				sprite.SortingOrder,
				sprite.SortingLayer,
				drawIndex);
			outInstances.back().Material = sprite.Material;
			outInstances.back().UvRect = cache.Geometry.Uv;
		}

		StaticRenderData& GetStaticSpriteCache(entt::registry& registry, EntityHandle entity) {
			StaticRenderData* cache = registry.try_get<StaticRenderData>(entity);
			return cache ? *cache : registry.emplace<StaticRenderData>(entity);
		}

		DynamicRenderData& GetDynamicSpriteCache(entt::registry& registry, EntityHandle entity) {
			DynamicRenderData* cache = registry.try_get<DynamicRenderData>(entity);
			return cache ? *cache : registry.emplace<DynamicRenderData>(entity);
		}

		bool IsFinite(const AABB& bounds) {
			return std::isfinite(bounds.Min.x)
				&& std::isfinite(bounds.Min.y)
				&& std::isfinite(bounds.Max.x)
				&& std::isfinite(bounds.Max.y);
		}

		int32_t CellCoord(float value, float cellSize) {
			const float scaled = value / cellSize;
			if (scaled <= static_cast<float>(std::numeric_limits<int32_t>::min())) {
				return std::numeric_limits<int32_t>::min();
			}
			if (scaled >= static_cast<float>(std::numeric_limits<int32_t>::max())) {
				return std::numeric_limits<int32_t>::max();
			}
			return static_cast<int32_t>(std::floor(scaled));
		}

		uint64_t CellKey(int32_t x, int32_t y) {
			return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32)
				| static_cast<uint32_t>(y);
		}

		void AddStaticEntryToGrid(StaticSpriteGrid& grid, uint32_t entryIndex) {
			const AABB& bounds = grid.Entries[entryIndex].Bounds;
			if (!IsFinite(bounds)) {
				grid.OverflowEntries.push_back(entryIndex);
				return;
			}

			const int32_t minX = CellCoord(bounds.Min.x, grid.CellSize);
			const int32_t maxX = CellCoord(bounds.Max.x, grid.CellSize);
			const int32_t minY = CellCoord(bounds.Min.y, grid.CellSize);
			const int32_t maxY = CellCoord(bounds.Max.y, grid.CellSize);
			if (maxX < minX || maxY < minY) {
				grid.OverflowEntries.push_back(entryIndex);
				return;
			}

			const int64_t cellsX = static_cast<int64_t>(maxX) - static_cast<int64_t>(minX) + 1;
			const int64_t cellsY = static_cast<int64_t>(maxY) - static_cast<int64_t>(minY) + 1;
			constexpr int64_t k_MaxCellsPerSprite = 256;
			if (cellsX <= 0 || cellsY <= 0 || cellsX * cellsY > k_MaxCellsPerSprite) {
				grid.OverflowEntries.push_back(entryIndex);
				return;
			}

			for (int32_t y = minY; y <= maxY; ++y) {
				for (int32_t x = minX; x <= maxX; ++x) {
					grid.Cells[CellKey(x, y)].push_back(entryIndex);
				}
			}
		}

		void RebuildStaticSpriteGrid(Scene& scene, StaticSpriteGrid& grid) {
			grid.Version = scene.GetStaticRenderDataVersion();
			grid.Entries.clear();
			grid.DrawIndices.clear();
			grid.Cells.clear();
			grid.OverflowEntries.clear();
			grid.QueryMarks.clear();
			grid.QueryStamp = 1;

			auto& registry = scene.GetRegistry();
			auto view = registry.view<Transform2DComponent, SpriteRendererComponent>(entt::exclude<DisabledTag>);
			grid.Entries.reserve(registry.view<StaticTag>().size());
			grid.DrawIndices.reserve(registry.view<SpriteRendererComponent>().size());

			uint32_t drawIndex = 0;
			for (auto entity : view) {
				const uint32_t currentDrawIndex = drawIndex++;
				grid.DrawIndices[static_cast<uint32_t>(entity)] = currentDrawIndex;
				if (!registry.all_of<StaticTag>(entity)) {
					continue;
				}

				const auto& transform = view.get<Transform2DComponent>(entity);
				const auto& sprite = view.get<SpriteRendererComponent>(entity);
				const uint32_t entryIndex = static_cast<uint32_t>(grid.Entries.size());
				grid.Entries.push_back(StaticSpriteEntry{
					entity,
					RefreshSpriteCache(GetStaticSpriteCache(registry, entity), transform, sprite),
					currentDrawIndex
				});
				AddStaticEntryToGrid(grid, entryIndex);
			}

			grid.QueryMarks.assign(grid.Entries.size(), 0);
		}

		StaticSpriteGrid& ResolveStaticSpriteGrid(Scene& scene) {
			StaticSpriteGrid& grid = g_StaticSpriteGrids[&scene];
			if (grid.Version != scene.GetStaticRenderDataVersion()) {
				RebuildStaticSpriteGrid(scene, grid);
			}
			return grid;
		}

		void AppendStaticSpriteInstance(Scene& scene,
			StaticSpriteGrid& grid,
			uint32_t entryIndex,
			const AABB& viewportAABB,
			std::vector<Instance44>& outInstances)
		{
			if (entryIndex >= grid.Entries.size() || entryIndex >= grid.QueryMarks.size()) return;
			if (grid.QueryMarks[entryIndex] == grid.QueryStamp) return;
			grid.QueryMarks[entryIndex] = grid.QueryStamp;

			const StaticSpriteEntry& entry = grid.Entries[entryIndex];
			if (!AABB::Intersects(viewportAABB, entry.Bounds)) {
				return;
			}

			auto& registry = scene.GetRegistry();
			if (!registry.valid(entry.Entity)
				|| !registry.all_of<Transform2DComponent, SpriteRendererComponent, StaticTag>(entry.Entity)
				|| registry.all_of<DisabledTag>(entry.Entity)) {
				scene.MarkStaticRenderDataDirty();
				return;
			}
			if (EditorVisibility::IsHidden(registry, entry.Entity)) return;

			const auto& transform = registry.get<Transform2DComponent>(entry.Entity);
			const auto& sprite = registry.get<SpriteRendererComponent>(entry.Entity);
			// Grid bounds only follow a rebuild, but a changed slice or flip still shows on the next frame.
			StaticRenderData& cache = GetStaticSpriteCache(registry, entry.Entity);
			RefreshSpriteCache(cache, transform, sprite);
			EmitSpriteInstance(outInstances, transform, sprite, cache, entry.DrawIndex);
		}

		void CollectStaticSpriteInstances(Scene& scene,
			StaticSpriteGrid& grid,
			const AABB& viewportAABB,
			std::vector<Instance44>& outInstances)
		{
			if (grid.Entries.empty()) {
				return;
			}

			++grid.QueryStamp;
			if (grid.QueryStamp == 0) {
				std::fill(grid.QueryMarks.begin(), grid.QueryMarks.end(), 0);
				grid.QueryStamp = 1;
			}

			if (!IsFinite(viewportAABB)) {
				for (uint32_t i = 0; i < static_cast<uint32_t>(grid.Entries.size()); ++i) {
					AppendStaticSpriteInstance(scene, grid, i, viewportAABB, outInstances);
				}
				return;
			}

			const int32_t minX = CellCoord(viewportAABB.Min.x, grid.CellSize);
			const int32_t maxX = CellCoord(viewportAABB.Max.x, grid.CellSize);
			const int32_t minY = CellCoord(viewportAABB.Min.y, grid.CellSize);
			const int32_t maxY = CellCoord(viewportAABB.Max.y, grid.CellSize);

			const int64_t cellsX = static_cast<int64_t>(maxX) - static_cast<int64_t>(minX) + 1;
			const int64_t cellsY = static_cast<int64_t>(maxY) - static_cast<int64_t>(minY) + 1;
			constexpr int64_t k_MaxQueryCells = 4096;
			if (maxX >= minX && maxY >= minY && cellsX > 0 && cellsY > 0 && cellsX * cellsY <= k_MaxQueryCells) {
				for (int32_t y = minY; y <= maxY; ++y) {
					for (int32_t x = minX; x <= maxX; ++x) {
						auto it = grid.Cells.find(CellKey(x, y));
						if (it == grid.Cells.end()) continue;
						for (uint32_t entryIndex : it->second) {
							AppendStaticSpriteInstance(scene, grid, entryIndex, viewportAABB, outInstances);
						}
					}
				}
			}
			else {
				for (uint32_t i = 0; i < static_cast<uint32_t>(grid.Entries.size()); ++i) {
					AppendStaticSpriteInstance(scene, grid, i, viewportAABB, outInstances);
				}
			}

			for (uint32_t entryIndex : grid.OverflowEntries) {
				AppendStaticSpriteInstance(scene, grid, entryIndex, viewportAABB, outInstances);
			}
		}

		void EnsureDynamicCacheObserver(entt::registry& registry) {
			if (g_DynamicRenderDataObservedRegistries.insert(&registry).second) {
				registry.on_destroy<SpriteRendererComponent>().connect<&OnSpriteRendererDestroyed>();
			}
		}

		// ── CPU collect path ────────────────────────────────────────────────
		TextureHandle ResolveTerrainTexture(uint64_t assetId, uint64_t& resolvedId, TextureHandle& resolved) {
			if (assetId == 0) return TextureHandle{};
			if (resolvedId != assetId || !TextureManager::IsValid(resolved)) {
				// The texture's .meta decides filter and wrap (terrain textures tile with Repeat).
				resolved = TextureManager::LoadTextureByUUID(assetId, Filter::Default);
				resolvedId = assetId;
			}
			return resolved;
		}

		// One sheared quad per segment for the fill and one for the edge; neighbours share their vertical edges.
		void CollectTerrainInstances(Scene& scene, const AABB& viewportAABB, std::vector<Instance44>& outInstances) {
			constexpr std::uint32_t k_TerrainDrawIndexBase = 0x40000000u;
			std::uint32_t drawIndex = k_TerrainDrawIndexBase;
			auto view = scene.GetRegistry().view<TerrainRenderer2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
			for (auto entity : view) {
				if (EditorVisibility::IsHidden(scene.GetRegistry(), entity)) continue;
				auto& terrain = view.get<TerrainRenderer2DComponent>(entity);
				const auto& transform = view.get<Transform2DComponent>(entity);
				const std::vector<Vec2>& points = terrain.Points;
				if (points.size() < 2) continue;
				const float sx = transform.Scale.x;
				const float sy = transform.Scale.y;
				if (std::abs(sx) < 1e-6f || std::abs(sy) < 1e-6f) continue;

				const TextureHandle fill = ResolveTerrainTexture(terrain.FillTexture, terrain.ResolvedFillId, terrain.ResolvedFill);
				const TextureHandle edge = ResolveTerrainTexture(terrain.EdgeTexture, terrain.ResolvedEdgeId, terrain.ResolvedEdge);
				const bool drawFill = terrain.FillTexture != 0 && terrain.FillDepth > 0.0f && terrain.FillColor.a > 0.0f;
				const bool drawEdge = terrain.EdgeTexture != 0 && terrain.EdgeThickness > 0.0f && terrain.EdgeColor.a > 0.0f;
				if (!drawFill && !drawEdge) continue;

				const float tileW = std::max(std::abs(terrain.FillTileSize.x), 1e-4f);
				const float tileH = std::max(std::abs(terrain.FillTileSize.y), 1e-4f);
				const float edgeTile = std::max(std::abs(terrain.EdgeTileLength), 1e-4f);
				float arc = terrain.EdgeTextureOffset * edgeTile;

				// Emits the quad between x0 and x1 whose top runs from yTop0 to yTop1 and that is `height` tall.
				auto emit = [&](float x0, float x1, float yTop0, float yTop1, float height, TextureHandle texture,
					const Color& color, short order, float u0, float u1, float v0, float v1, float uvShear) {
					const float w = x1 - x0;
					const float slope = (yTop1 - yTop0) / w;
					const Vec2 localCenter{ 0.5f * (x0 + x1), 0.5f * (yTop0 + yTop1) - 0.5f * height };
					const Vec2 worldCenter = transform.TransformPoint(localCenter);
					const Vec2 scale{ w * sx, height * sy };
					const float lowY = std::min(yTop0, yTop1) - height;
					const float highY = std::max(yTop0, yTop1);
					const AABB bounds = CreateQuadAABB(worldCenter,
						Vec2{ std::abs(scale.x), std::abs((highY - lowY) * sy) }, transform.Rotation);
					if (!AABB::Intersects(viewportAABB, bounds)) return;
					Instance44 instance(worldCenter, scale, transform.Rotation, color, texture, order, terrain.SortingLayer, drawIndex++);
					instance.Shear = slope * sy / sx;
					instance.UvShear = uvShear;
					instance.UvRect = SpriteUVRect{ u0, v0, u1, v1 };
					outInstances.push_back(instance);
				};

				for (size_t i = 0; i + 1 < points.size(); ++i) {
					const Vec2 a = points[i];
					const Vec2 b = points[i + 1];
					const float segmentLength = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
					if (b.x - a.x <= 1e-5f) {
						arc += segmentLength;
						continue;
					}
					if (drawFill) {
						const float depth = terrain.FillDepth;
						if (terrain.FillMapping == TerrainFillMapping::World) {
							const float v0 = -a.y / tileH;
							emit(a.x, b.x, a.y, b.y, depth, fill, terrain.FillColor, terrain.SortingOrder,
								a.x / tileW, b.x / tileW, v0, v0 + depth / tileH, -(b.y - a.y) / tileH);
						}
						else {
							emit(a.x, b.x, a.y, b.y, depth, fill, terrain.FillColor, terrain.SortingOrder,
								a.x / tileW, b.x / tileW, 0.0f, depth / tileH, 0.0f);
						}
					}
					if (drawEdge) {
						emit(a.x, b.x, a.y + terrain.EdgeOffset, b.y + terrain.EdgeOffset, terrain.EdgeThickness, edge,
							terrain.EdgeColor, terrain.EdgeSortingOrder,
							arc / edgeTile, (arc + segmentLength) / edgeTile, 0.0f, 1.0f, 0.0f);
					}
					arc += segmentLength;
				}
			}
		}

		size_t CollectSpriteInstances(Scene& scene,
			const AABB& viewportAABB,
			std::vector<Instance44>& outInstances,
			std::vector<TextureHandle>& outTextures,
			ParticleQualityLevel particleQuality)
		{
			FUNKE_PROFILE_SCOPE("Renderer2D.Collect");
			outInstances.clear();
			outTextures.clear();
			auto& registry = scene.GetRegistry();
			EnsureDynamicCacheObserver(registry);
			StaticSpriteGrid* staticGrid = nullptr;
			if (registry.view<StaticTag>().size() > 0) {
				staticGrid = &ResolveStaticSpriteGrid(scene);
			}

			// Owning group: no other site groups these two components — overlapping ownership would assert at startup.
			auto group = registry.group<Transform2DComponent, SpriteRendererComponent>(
				entt::get<>, entt::exclude<DisabledTag, StaticTag>);
			const size_t dynamicHint = group.size();
			const size_t staticHint = staticGrid ? staticGrid->Entries.size() : 0;
			outInstances.reserve(dynamicHint + staticHint);

			g_DynamicCandidates.clear();
			g_DynamicCandidates.reserve(dynamicHint);
			uint32_t dynamicDrawIndex = 0;
			for (auto entity : group) {
				uint32_t currentDrawIndex = dynamicDrawIndex++;
				if (EditorVisibility::IsHidden(registry, entity)) continue;
				if (staticGrid) {
					auto drawIndexIt = staticGrid->DrawIndices.find(static_cast<uint32_t>(entity));
					if (drawIndexIt != staticGrid->DrawIndices.end()) {
						currentDrawIndex = drawIndexIt->second;
					}
				}
				// Pre-emplace to avoid sparse-set resize races in the parallel pass.
				if (!registry.all_of<DynamicRenderData>(entity)) {
					registry.emplace<DynamicRenderData>(entity);
				}
				g_DynamicCandidates.push_back({ entity, currentDrawIndex });
			}

			const size_t candidateCount = g_DynamicCandidates.size();
			const bool useParallel = candidateCount >= k_ParallelCollectMinCandidates
				&& JobSystem::IsInitialized()
				&& JobSystem::CanParallelize(ParallelWorkload::Rendering2D);

			if (useParallel) {
				for (auto& ws : g_WorkerScratch) {
					ws.Instances.clear();
				}

				ParallelFor(0, candidateCount, [&](size_t lo, size_t hi) {
					int wi = JobSystem::GetWorkerIndex();
					if (wi < 0 || wi >= static_cast<int>(k_MaxWorkers)) {
						wi = static_cast<int>(k_CallerSlot); // render thread work-steals inline — must use its own slot
					}
					auto& localInst = g_WorkerScratch[wi].Instances;

					for (size_t i = lo; i < hi; ++i) {
						const auto& cand = g_DynamicCandidates[i];
						const auto& t = group.get<Transform2DComponent>(cand.Entity);
						const auto& spr = group.get<SpriteRendererComponent>(cand.Entity);

						DynamicRenderData& cache = registry.get<DynamicRenderData>(cand.Entity);
						if (!AABB::Intersects(viewportAABB, RefreshSpriteCache(cache, t, spr))) {
							continue;
						}
						EmitSpriteInstance(localInst, t, spr, cache, cand.DrawIndex);
					}
				}, /*grainSize*/ 2048);

				for (auto& ws : g_WorkerScratch) {
					if (ws.Instances.empty()) continue;
					outInstances.insert(outInstances.end(),
						ws.Instances.begin(), ws.Instances.end());
				}
			} else {
				// Small N: serial path, no job overhead.
				for (const auto& cand : g_DynamicCandidates) {
					const auto& t = group.get<Transform2DComponent>(cand.Entity);
					const auto& s = group.get<SpriteRendererComponent>(cand.Entity);
					DynamicRenderData& cache = GetDynamicSpriteCache(registry, cand.Entity);
					if (!AABB::Intersects(viewportAABB, RefreshSpriteCache(cache, t, s))) {
						continue;
					}
					EmitSpriteInstance(outInstances, t, s, cache, cand.DrawIndex);
				}
			}

			if (staticGrid) {
				CollectStaticSpriteInstances(scene, *staticGrid, viewportAABB, outInstances);
			}

			// Particles get draw indices from their own high range, counted before culling: using
			// outInstances.size() made their order relative to equal-layer sprites depend on how many
			// sprites survived culling, so it flipped as the camera moved.
			constexpr std::uint32_t k_ParticleDrawIndexBase = 0x80000000u;
			std::uint32_t particleDrawIndex = k_ParticleDrawIndexBase;
			auto particleView = scene.GetRegistry().view<ParticleSystem2DComponent>(entt::exclude<DisabledTag>);
			for (auto entity : particleView) {
				if (particleQuality == ParticleQualityLevel::Off) break;
				if (EditorVisibility::IsHidden(scene.GetRegistry(), entity)) continue;
				const auto& particleSystem = particleView.get<ParticleSystem2DComponent>(entity);
				const TextureHandle texture = particleSystem.GetTextureHandle();
				const auto particles = particleSystem.GetParticles();
				const size_t renderCount = std::min<size_t>(particles.size(),
					ParticleQualityPolicy::EffectiveLimit(
						particleSystem.RenderingSettings.MaxParticles, particleQuality));
				const size_t firstParticle = particles.size() - renderCount;
				for (size_t particleIndex = firstParticle; particleIndex < particles.size(); ++particleIndex) {
					const auto& particle = particles[particleIndex];
					const std::uint32_t drawIndex = particleDrawIndex++;
					Vec2 position = particle.Transform.Position;
					Vec2 scale = particle.Transform.Scale;
					float rotation = particle.Transform.Rotation;
					// No emitter transform (a 2D system on a 3D or UI entity): draw as world space instead of asserting.
					const Transform2DComponent* emitterTransform =
						particleSystem.EmissionSettings.EmissionSpace == ParticleSystem2DComponent::Space::Local
						? particleSystem.TryGetEmitterTransform() : nullptr;
					if (emitterTransform) {
						position = emitterTransform->TransformPoint(position);
						scale = Vec2{
							scale.x * emitterTransform->Scale.x,
							scale.y * emitterTransform->Scale.y
						};
						rotation += emitterTransform->Rotation;
					}
					if (!AABB::Intersects(viewportAABB, CreateQuadAABB(position, scale, rotation))) {
						continue;
					}
					outInstances.emplace_back(
						position,
						scale,
						rotation,
						particle.Color,
						texture,
						particleSystem.RenderingSettings.SortingOrder,
						particleSystem.RenderingSettings.SortingLayer,
						drawIndex);
				}
			}

			CollectTerrainInstances(scene, viewportAABB, outInstances);
			Mesh2DRenderer::Collect(scene, viewportAABB, outInstances);

			for (const auto& [token, contributor] : g_InstanceContributors) {
				(void)token;
				if (contributor) {
					contributor(scene, viewportAABB, outInstances);
				}
			}

			outTextures.reserve(outInstances.size());
			for (const Instance44& instance : outInstances) {
				outTextures.push_back(instance.TextureHandle);
			}
			return outInstances.size();
		}

		inline uint64_t PackSortKey(const Instance44& inst) {
			// XOR 0x8000 biases signed→unsigned for sorting; addition would be signed-overflow UB near INT16_MAX.
			const uint16_t orderBiased = static_cast<uint16_t>(inst.SortingOrder) ^ uint16_t(0x8000);
			return (static_cast<uint64_t>(inst.SortingLayer) << 56)
				 | (static_cast<uint64_t>(orderBiased)       << 32)
				 | static_cast<uint64_t>(inst.DrawIndex);
		}

		std::vector<uint64_t> g_RadixKeys;
		std::vector<size_t>   g_RadixIndicesB;  // g_SortIndexScratch is the A buffer
		constexpr size_t k_RadixSortMinElements = 4096;

		void SortInstancesInPlace(size_t n) {
			if (n < 2) return;
			FUNKE_PROFILE_SCOPE("Renderer2D.Sort");
			auto sortLess = [](const Instance44& a, const Instance44& b) {
				if (a.SortingLayer != b.SortingLayer) return a.SortingLayer < b.SortingLayer;
				if (a.SortingOrder != b.SortingOrder) return a.SortingOrder < b.SortingOrder;
				return a.DrawIndex < b.DrawIndex;
			};

			bool alreadySorted = true;
			for (size_t k = 1; k < n; ++k) {
				if (sortLess(g_InstancesScratch[k], g_InstancesScratch[k - 1])) {
					alreadySorted = false;
					break;
				}
			}
			if (alreadySorted) return;

			g_SortIndexScratch.resize(n);
			for (size_t k = 0; k < n; ++k) g_SortIndexScratch[k] = k;

			if (n < k_RadixSortMinElements) {
				// Small N: std::sort beats radix's 8-pass linear cost.
				std::sort(g_SortIndexScratch.begin(), g_SortIndexScratch.end(),
					[](size_t a, size_t b) {
						const auto& ia = g_InstancesScratch[a];
						const auto& ib = g_InstancesScratch[b];
						if (ia.SortingLayer != ib.SortingLayer) return ia.SortingLayer < ib.SortingLayer;
						if (ia.SortingOrder != ib.SortingOrder) return ia.SortingOrder < ib.SortingOrder;
						return ia.DrawIndex < ib.DrawIndex;
					});
			} else {
				g_RadixKeys.resize(n);
				g_RadixIndicesB.resize(n);
				for (size_t k = 0; k < n; ++k) {
					g_RadixKeys[k] = PackSortKey(g_InstancesScratch[k]);
				}

				std::vector<size_t>* src = &g_SortIndexScratch;
				std::vector<size_t>* dst = &g_RadixIndicesB;

				for (int byteIdx = 0; byteIdx < 8; ++byteIdx) {
					const int shift = byteIdx * 8;
					uint32_t counts[256] = {};

					for (size_t k = 0; k < n; ++k) {
						const uint8_t bin = static_cast<uint8_t>((g_RadixKeys[(*src)[k]] >> shift) & 0xFF);
						++counts[bin];
					}

					// Exclusive prefix sum -> bin-start offsets.
					uint32_t sum = 0;
					for (int b = 0; b < 256; ++b) {
						const uint32_t c = counts[b];
						counts[b] = sum;
						sum += c;
					}

					for (size_t k = 0; k < n; ++k) {
						const size_t srcIdx = (*src)[k];
						const uint8_t bin = static_cast<uint8_t>((g_RadixKeys[srcIdx] >> shift) & 0xFF);
						(*dst)[counts[bin]++] = srcIdx;
					}

					std::swap(src, dst);
				}

				if (src != &g_SortIndexScratch) {
					g_SortIndexScratch = *src;
				}
			}

			// READ-direction permutation (sorted[k]=src[idx[k]]): walk cycles — do NOT use swap-as-you-go (WRITE direction) which would mis-sort.
			for (size_t i = 0; i < n; ++i) {
				if (g_SortIndexScratch[i] == i) continue;
				Instance44    holdInst = g_InstancesScratch[i];
				TextureHandle holdTex  = g_TexturesScratch[i];
				size_t j = i;
				while (g_SortIndexScratch[j] != i) {
					const size_t src = g_SortIndexScratch[j];
					g_InstancesScratch[j] = g_InstancesScratch[src];
					g_TexturesScratch[j]  = g_TexturesScratch[src];
					g_SortIndexScratch[j] = j; // mark settled
					j = src;
				}
				g_InstancesScratch[j] = holdInst;
				g_TexturesScratch[j]  = holdTex;
				g_SortIndexScratch[j] = j;
			}
		}

		// ── GPU resource helpers ────────────────────────────────────────────

		bool EnsureUniformBuffer(wgpu::Device device) {
			if (g_UniformBuffer) return true;
			wgpu::BufferDescriptor desc{};
			desc.size  = 64;  // mat4x4<f32>
			desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
			desc.label = "renderer2d-viewproj-ubo";
			g_UniformBuffer = device.CreateBuffer(&desc);
			if (!g_UniformBuffer) {
				FNK_CORE_ERROR_TAG("Renderer2D", "Failed to create uniform buffer");
				return false;
			}
			return true;
		}

		uint32_t InstanceWindowLimit() {
			uint64_t limit = std::min<uint64_t>(WebGPUBackend::GetMaxBufferSize() / sizeof(SpriteInstance), UINT32_MAX);
			if (const char* text = std::getenv("FUNKE_TEST_SPRITE_BUFFER_INSTANCES")) {
				uint64_t requested = 0;
				const char* end = text + std::strlen(text);
				const auto parsed = std::from_chars(text, end, requested);
				if (parsed.ec == std::errc{} && parsed.ptr == end && requested != 0) limit = std::min(limit, requested);
			}
			return static_cast<uint32_t>(limit);
		}

		bool EnsureInstanceBuffer(wgpu::Device device, uint32_t neededInstances, uint32_t maxInstances) {
			if (g_InstanceBufferCapacity >= neededInstances && g_InstanceBufferCapacity <= maxInstances && g_InstanceBuffer) return true;

			// Over maxBufferSize Dawn returns an error buffer (never null); caching it as the capacity would
			// blank all sprites permanently. Refuse instead, and never grow past the limit.
			if (neededInstances > maxInstances) {
				static bool s_LoggedOverLimit = false;
				if (!s_LoggedOverLimit) {
					s_LoggedOverLimit = true;
					FNK_CORE_ERROR_TAG("Renderer2D",
						"Sprite window of {} instances exceeds the GPU buffer limit ({})",
						neededInstances, maxInstances);
				}
				return false;
			}

			uint64_t newCapacity = g_InstanceBufferCapacity > 0 ? g_InstanceBufferCapacity : 256;
			while (newCapacity < neededInstances) newCapacity *= 2;
			newCapacity = std::min<uint64_t>(newCapacity, maxInstances);

			wgpu::BufferDescriptor desc{};
			desc.size  = newCapacity * sizeof(SpriteInstance);
			desc.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
			desc.label = "renderer2d-instance-vbo";
			wgpu::Buffer buf = device.CreateBuffer(&desc);
			if (!buf) {
				FNK_CORE_ERROR_TAG("Renderer2D",
					"Failed to create instance buffer (cap={})", newCapacity);
				return false;
			}
			g_InstanceBuffer         = std::move(buf);
			g_InstanceBufferCapacity = static_cast<uint32_t>(newCapacity);
			return true;
		}

		wgpu::BindGroup ResolveBindGroup(wgpu::Device device,
			TextureHandle handle,
			TextureHandle maskHandle)
		{
			Texture2D* tex = TextureManager::GetTexture(handle);
			Texture2D* maskTex = TextureManager::GetTexture(maskHandle);
			if (!tex || !tex->IsValid() || !maskTex || !maskTex->IsValid()) return nullptr;
			const uint64_t poolId = tex->GetHandle();
			const uint64_t maskPoolId = maskTex->GetHandle();

			const auto lookup = WebGPUBackend::LookupTexture2D(poolId);
			const auto maskLookup = WebGPUBackend::LookupTexture2D(maskPoolId);
			if (!lookup.Valid || !lookup.View || !lookup.SceneSampler
				|| !maskLookup.Valid || !maskLookup.View || !maskLookup.Sampler) {
				return nullptr;
			}

			const BindGroupKey key{ poolId, maskPoolId };
			auto cacheIt = g_BindGroupCache.find(key);
			if (cacheIt != g_BindGroupCache.end()) {
				const CachedBindGroup& cached = cacheIt->second;
				if (cached.Sampler.Get() == lookup.SceneSampler.Get()
					&& cached.View.Get() == lookup.View.Get()
					&& cached.MaskSampler.Get() == maskLookup.Sampler.Get()
					&& cached.MaskView.Get() == maskLookup.View.Get()) {
					return cached.Group;
				}
				// Sampler or view rebuilt under us (filter change, texture
				// quality setting, hot reload) — drop the stale group so we
				// recreate one against the current handles.
				g_BindGroupCache.erase(cacheIt);
			}

			wgpu::BindGroupEntry entries[5] = {};
			entries[0].binding = 0;
			entries[0].buffer  = g_UniformBuffer;
			entries[0].offset  = 0;
			entries[0].size    = 64;
			entries[1].binding     = 1;
			entries[1].textureView = lookup.View;
			entries[2].binding = 2;
			entries[2].sampler = lookup.SceneSampler;
			entries[3].binding     = 3;
			entries[3].textureView = maskLookup.View;
			entries[4].binding = 4;
			entries[4].sampler = maskLookup.Sampler;

			wgpu::BindGroupDescriptor desc{};
			desc.layout     = WebGPUSpriteResources::GetBindGroupLayout();
			desc.entryCount = 5;
			desc.entries    = entries;
			desc.label      = "renderer2d-sprite-bindgroup";

			wgpu::BindGroup bg = device.CreateBindGroup(&desc);
			if (!bg) return nullptr;
			g_BindGroupCache.emplace(key, CachedBindGroup{
				bg, lookup.SceneSampler, lookup.View, maskLookup.Sampler, maskLookup.View });
			return bg;
		}
	}

	// ── Renderer2D ──────────────────────────────────────────────────────────

	Renderer2D::Renderer2D() = default;
	Renderer2D::~Renderer2D() = default;

	void Renderer2D::Initialize() {
		Profiler::Register("Renderer2D.DrawBundle");
		WebGPUSpriteResources::Acquire();
		// Evict cache entry before GPU teardown — stale group holding freed TextureView causes use-after-free on next draw.
		if (g_TextureDestroyListenerToken == 0) {
			g_TextureDestroyListenerToken = TextureManager::AddDestroyListener(
				[](TextureHandle handle) {
					Texture2D* tex = TextureManager::GetTexture(handle);
					if (!tex) return;
					g_BindGroupCache.clear();
					ClearSpriteDrawBundles();
				});
		}

#ifdef FUNKE_PROFILER_ENABLED
		m_GpuTimer = std::make_unique<GpuTimer>();
		m_GpuTimer->Initialize();
#endif

		if (!m_PostProcessor.Initialize()) {
			FNK_CORE_WARN_TAG("Renderer2D",
				"PostProcessor::Initialize failed — scene will render direct to caller (no PP)");
		}

		g_CustomSprites = std::make_unique<CustomSpriteDrawer>();
		if (!g_CustomSprites->Initialize("renderer2d-custom")) {
			FNK_CORE_WARN_TAG("Renderer2D", "Custom shader resources unavailable; sprite materials draw with the standard shader");
			g_CustomSprites.reset();
		}

		m_TextRenderer = std::make_unique<TextRenderer>();
		m_TextRenderer->Initialize();
		if (!m_TextRenderer->IsInitialized()) {
			FNK_CORE_WARN_TAG("Renderer2D",
				"World text renderer failed to initialize — TextRenderer on Transform2D entities will not draw");
			m_TextRenderer.reset();
		}

		m_IsInitialized = true;
	}

	void Renderer2D::Shutdown() {
		for (const auto& [token, effect] : g_SceneEffects) {
			if (effect.Shutdown) effect.Shutdown();
		}
		if (!m_IsInitialized) return;
		ClearSpriteDrawBundles();
		WebGPUSpriteResources::Release();

		if (g_TextureDestroyListenerToken != 0) {
			TextureManager::RemoveDestroyListener(g_TextureDestroyListenerToken);
			g_TextureDestroyListenerToken = 0;
		}

#ifdef FUNKE_PROFILER_ENABLED
		// MUST shut down before WebGPUApi::Shutdown — QuerySet + readback buffers hold Dawn handles.
		if (m_GpuTimer) {
			m_GpuTimer->Shutdown();
			m_GpuTimer.reset();
		}
#endif

		// MUST precede WebGPUApi::Shutdown — FBO and pipelines hold Dawn handles.
		if (m_TextRenderer) {
			m_TextRenderer->Shutdown();
			m_TextRenderer.reset();
		}
		m_SceneTargets.Clear();
		m_PostProcessTargets.Clear();
		m_AntiAliasTargets.Clear();
		m_PostProcessor.Shutdown();

		g_BindGroupCache.clear();
		g_CustomSprites.reset();
		Mesh2DRenderer::Shutdown();
		CustomShaderLibrary::Clear();
		g_StaticSpriteGrids.clear();
		g_DynamicRenderDataObservedRegistries.clear();
		g_InstanceBuffer         = nullptr;
		g_InstanceBufferCapacity = 0;
		g_UniformBuffer          = nullptr;
		g_InstanceSubmitSerial = UINT64_MAX;

		m_IsInitialized = false;
	}

	void Renderer2D::ClearSceneCache(const Scene* scene) {
		ClearSpriteDrawBundles();
		if (!scene) {
			g_StaticSpriteGrids.clear();
			// Also clear: a dangling ptr at the same address would silently skip on_destroy connect for the new registry.
			g_DynamicRenderDataObservedRegistries.clear();
			return;
		}
		g_StaticSpriteGrids.erase(scene);
		g_DynamicRenderDataObservedRegistries.erase(
			const_cast<entt::registry*>(&scene->GetRegistry()));
	}

	void Renderer2D::BeginFrame() {
		for (size_t i = g_SpriteDrawBundleIndex; i < g_SpriteDrawBundles.size(); ++i) g_SpriteDrawBundles[i].Reset();
		g_SpriteDrawBundleIndex = 0;
		m_DrawCallsCount = 0;
		// Preserve while enabled: the throttled Game View would otherwise flicker the overlay to 0 between renders.
		m_RenderLoopDuration = 0.0f;
		if (!m_IsInitialized || !m_IsEnabled) {
			m_RenderedInstancesCount = 0;
		}
		// GpuTimer::OnFrameStart (deferred MapAsync) MUST NOT run here — Layer.OnPreRender calls RenderSceneWithVP before BeginFrame; MapAsync here would race the same-frame Submit.
		if (m_SkipBeginFrameRender) return;
		if (!m_SceneProvider) return;

		Camera2DComponent* cam = Camera2DComponent::GetMain();
		if (!cam || !cam->IsValid()) return;

		RenderApi::BindDefaultFramebuffer();

		// Clear swap chain to BLACK for aspect-locked letterbox bars before the sub-rect blit; restore camera clear color immediately after.
		Viewport* mainViewport = Window::GetMainViewport();
		const bool hasLetterbox = mainViewport && mainViewport->HasLetterbox();
		if (m_ComposeOverTarget) {
			// Renderer3D already cleared and drew this frame.
		}
		else if (hasLetterbox) {
			RenderApi::SetClearColor(Color{ 0.0f, 0.0f, 0.0f, 1.0f });
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			// Restore camera clear color so the scene FBO (not just the letterbox bars) uses it.
			RenderApi::SetClearColor(cam->GetClearColor());
		} else {
			// Standard path: clear swap chain to camera color.
			RenderApi::SetClearColor(cam->GetClearColor());
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
		}

		if (!m_IsInitialized || !m_IsEnabled) return;

		cam->UpdateViewport();

		const glm::mat4 vp = cam->GetViewProjectionMatrix();
		const AABB viewAABB = cam->GetViewportAABB();
		RenderScenesWithVP(m_SceneProvider, vp, viewAABB);
	}

	void Renderer2D::EndFrame() {
		FUNKE_PROFILE_VALUE("Batches", static_cast<float>(m_DrawCallsCount));
		FUNKE_PROFILE_VALUE("Rendered Sprites", static_cast<float>(m_RenderedInstancesCount));

#ifdef FUNKE_PROFILER_ENABLED
		if (m_GpuTimer) {
			m_GpuTimer->PollAndPublish();
		}
#endif
	}

	void Renderer2D::OnAfterPresent() {
#ifdef FUNKE_PROFILER_ENABLED
		// MUST run here (post-Present): MapAsync earlier races the same-frame CopyBufferToBuffer; Dawn rejects the command buffer.
		if (m_GpuTimer) {
			m_GpuTimer->OnFrameStart();
		}
#endif
	}

	void Renderer2D::RenderSceneWithVP(Scene& scene,
		const glm::mat4& vp, const AABB& viewportAABB)
	{
		RenderScenesWithVP([&](const auto& render) { render(scene); }, vp, viewportAABB);
	}

	void Renderer2D::RenderScenesWithVP(const SceneProvider& scenes,
		const glm::mat4& vp, const AABB& viewportAABB)
	{
		if (!m_IsInitialized || !m_IsEnabled || !scenes) return;
		if (!WebGPUSpriteResources::IsReady()) return;

		const auto renderStart = std::chrono::steady_clock::now();
        Diagnostics::DebugStats::Scope debugTiming(Diagnostics::DebugStats::Timing::RenderCpu);
		auto finishTiming = [&]() {
			m_RenderLoopDuration = std::chrono::duration<float, std::milli>(
				std::chrono::steady_clock::now() - renderStart).count();
			Profiler::PushSample("Rendering", m_RenderLoopDuration);
			};

		g_CombinedInstancesScratch.clear();
		g_CombinedTexturesScratch.clear();
		Mesh2DRenderer::BeginCollect();
		struct SceneDraw {
			Scene* Value;
			size_t Begin;
			size_t End;
			bool HasText;
		};
		std::vector<SceneDraw> sceneDraws;
		scenes([&](Scene& scene) {
			const size_t begin = g_CombinedInstancesScratch.size();
			const size_t sceneCount = CollectSpriteInstances(scene, viewportAABB, g_InstancesScratch, g_TexturesScratch,
				m_ViewOptions.Particles ? m_GraphicsSettings.ParticleQuality : ParticleQualityLevel::Off);
			SortInstancesInPlace(sceneCount);
			FUNKE_PROFILE_VALUE("Renderer2D.InstanceCopyBytes", float(g_InstancesScratch.size() * sizeof(Instance44)));
			g_CombinedInstancesScratch.insert(g_CombinedInstancesScratch.end(), g_InstancesScratch.begin(), g_InstancesScratch.end());
			g_CombinedTexturesScratch.insert(g_CombinedTexturesScratch.end(), g_TexturesScratch.begin(), g_TexturesScratch.end());
			bool hasText = false;
			if (m_TextRenderer) {
				auto text = scene.GetRegistry().view<TextRendererComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
				hasText = text.begin() != text.end();
			}
			FUNKE_PROFILE_VALUE("Renderer2D.SceneDrawGrowths", sceneDraws.size() == sceneDraws.capacity() ? 1.0f : 0.0f);
			sceneDraws.push_back({ &scene, begin, g_CombinedInstancesScratch.size(), hasText });
		});
		g_InstancesScratch.swap(g_CombinedInstancesScratch);
		g_TexturesScratch.swap(g_CombinedTexturesScratch);
		const size_t n = g_InstancesScratch.size();
		m_RenderedInstancesCount = n;

		const auto callerSnap = WebGPUBackend::SaveBoundTarget();
		const auto callerInfo = WebGPUBackend::BeginRenderToCurrentTarget();
		if (!callerInfo.Valid) {
			finishTiming();
			return;
		}

		const PostProcessing2DComponent* ppSettings = nullptr;
		if (m_PostProcessor.IsInitialized() && m_PostProcessingEnabled && m_GraphicsSettings.PostProcessingEnabled) {
			if (Camera2DComponent* mainCam = Camera2DComponent::GetMain()) {
				if (mainCam->IsPostProcessingEnabled()) {
					if (Scene* camScene = mainCam->GetOwnerScene()) {
						const EntityHandle camEntity = mainCam->GetOwnerEntity();
						if (camEntity != entt::null) {
							ppSettings = camScene->GetRegistry().try_get<PostProcessing2DComponent>(camEntity);
						}
					}
				}
			}
		}
		const bool hasEnabledEffect = ppSettings && ppSettings->HasEnabledEffect();
		Viewport* mvp = Window::GetMainViewport();
		const bool aspectLocked = callerInfo.IsSwapChain && mvp && mvp->HasLetterbox()
			&& m_PostProcessor.IsInitialized();
		const int targetWidth = aspectLocked
			? mvp->GetWidth()
			: static_cast<int>(callerInfo.Width);
		const int targetHeight = aspectLocked
			? mvp->GetHeight()
			: static_cast<int>(callerInfo.Height);
		const bool scaled = m_PostProcessor.IsInitialized() && m_GraphicsSettings.RenderScale < 1.0f;
		const int fboWidth = scaled
			? std::max(1, static_cast<int>(std::lround(targetWidth * m_GraphicsSettings.RenderScale)))
			: targetWidth;
		const int fboHeight = scaled
			? std::max(1, static_cast<int>(std::lround(targetHeight * m_GraphicsSettings.RenderScale)))
			: targetHeight;
		const bool hasWorldText = std::any_of(sceneDraws.begin(), sceneDraws.end(), [](const auto& draw) { return draw.HasText; });

		// Nothing drawn (a UI-only screen) means no edges: skip the two full-screen passes.
		// MSAA4x is for 3D geometry only; sprites keep their edges as with Off.
		const bool antiAlias = m_PostProcessor.IsInitialized() && m_PostProcessingEnabled
			&& m_GraphicsSettings.AntiAliasing == AntiAliasingMode::FXAA && (n > 0 || hasWorldText);
		std::vector<SceneEffect> sceneEffects;
		if (m_ViewOptions.SceneEffects && m_PostProcessor.IsInitialized() && RenderApi::GetPolygonMode() != PolygonMode::Wireframe) {
			for (const auto& [token, effect] : g_SceneEffects) {
				if (effect.IsActive(scenes)) sceneEffects.push_back(effect);
			}
		}
		bool usePostProcess = hasEnabledEffect || aspectLocked || scaled || antiAlias || !sceneEffects.empty();

		Framebuffer* sceneFbo = nullptr;
		if (usePostProcess) {
			sceneFbo = m_SceneTargets.Acquire({ fboWidth, fboHeight, TextureFormat::RGBA16F, 1, true });
			if (!sceneFbo) {
				usePostProcess = false;
			}
		}

		// Composing over 3D with nothing to draw: an empty intermediate would only add a blit.
		if (n == 0 && !hasWorldText && (!usePostProcess || m_ComposeOverTarget)) {
			finishTiming();
			return;
		}

		if (usePostProcess) {
			RenderApi::BindFramebuffer(*sceneFbo);
			RenderApi::SetViewport(0, 0, fboWidth, fboHeight);
			if (RenderApi::GetPolygonMode() == PolygonMode::Wireframe || m_ComposeOverTarget) {
				const Color savedClear = RenderApi::GetClearColor();
				RenderApi::SetClearColor(Color{ 0.0f, 0.0f, 0.0f, 0.0f });
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				RenderApi::SetClearColor(savedClear);
			} else {
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			}
		}

		// Sprite pass — only when there are sprites to draw. When n == 0
		// with PP enabled we fall through to the PostProcessor below so
		// effects still apply to the cleared intermediate background.
		const size_t windowLimit = InstanceWindowLimit();
		size_t uploadedBegin = n, uploadedEnd = n;
		bool spritePassFailed = false;
		auto renderSpriteWindow = [&](size_t firstInstance, size_t endInstance) {
			if (firstInstance == endInstance) return;
			auto target = WebGPUBackend::BeginRenderToCurrentTarget();
			if (!target.Valid) {
				spritePassFailed = true;
				return;
			}
			auto abortSpritePass = [&]() {
				spritePassFailed = true;
			};

			wgpu::Device device = WebGPUBackend::GetDevice();
			wgpu::Queue  queue  = WebGPUBackend::GetQueue();
			if (!device || !queue) {
				abortSpritePass();
				return;
			}

			const bool wireframePass = RenderApi::GetPolygonMode() == PolygonMode::Wireframe;
			const auto pipelineMode = wireframePass
				? WebGPUSpriteResources::SpritePipelineMode::Wireframe
				: WebGPUSpriteResources::SpritePipelineMode::Filled;
			wgpu::RenderPipeline pipeline = WebGPUSpriteResources::GetSpritePipeline(
				target.ColorFormat, target.HasDepth, pipelineMode);
			if (!pipeline) {
				FNK_CORE_WARN_TAG("Renderer2D",
					"No pipeline for color-format {} (hasDepth={}) — skipping submit",
					static_cast<int>(target.ColorFormat), target.HasDepth);
				abortSpritePass();
				return;
			}

			if (firstInstance < uploadedBegin || endInstance > uploadedEnd) {
				FUNKE_PROFILE_SCOPE("Renderer2D.Upload");
				if (g_InstanceSubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
				if (!EnsureUniformBuffer(device)) {
					abortSpritePass();
					return;
				}
				queue.WriteBuffer(g_UniformBuffer, 0, glm::value_ptr(vp), 64);

				const size_t windowBegin = firstInstance / windowLimit * windowLimit;
				const size_t windowEnd = windowBegin + std::min(windowLimit, n - windowBegin);
				const size_t windowCount = windowEnd - windowBegin;
				if (!EnsureInstanceBuffer(device, static_cast<uint32_t>(windowCount), static_cast<uint32_t>(windowLimit))) {
					abortSpritePass();
					return;
				}
				g_GpuInstanceScratch.resize(windowCount);
				for (size_t k = 0; k < windowCount; ++k) {
					WebGPUSpriteResources::EncodeInstance44(g_InstancesScratch[windowBegin + k], g_GpuInstanceScratch[k]);
				}
				queue.WriteBuffer(g_InstanceBuffer, 0,
					g_GpuInstanceScratch.data(),
					windowCount * sizeof(SpriteInstance));
				FUNKE_PROFILE_VALUE("Renderer2D.UploadBytes", float(windowCount * sizeof(SpriteInstance)));
				uploadedBegin = windowBegin;
				uploadedEnd = windowEnd;
			}

			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) {
				abortSpritePass();
				return;
			}

			FUNKE_PROFILE_SCOPE("Renderer2D.Submit");
			wgpu::RenderPassColorAttachment colorAtt{};
			colorAtt.view       = target.ColorView;
			colorAtt.loadOp     = wgpu::LoadOp::Load;
			colorAtt.storeOp    = wgpu::StoreOp::Store;
			colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

			wgpu::RenderPassDepthStencilAttachment depthAtt{};
			if (target.HasDepth) {
				depthAtt.view              = target.DepthView;
				depthAtt.depthLoadOp       = wgpu::LoadOp::Load;
				// Ignored for Load, but browsers reject the non-finite default.
				depthAtt.depthClearValue   = 1.0f;
				depthAtt.depthStoreOp      = wgpu::StoreOp::Store;
				depthAtt.stencilLoadOp     = wgpu::LoadOp::Load;
				depthAtt.stencilStoreOp    = wgpu::StoreOp::Store;
			}

			wgpu::RenderPassDescriptor passDesc{};
			passDesc.label                  = "renderer2d-sprites";
			passDesc.colorAttachmentCount   = 1;
			passDesc.colorAttachments       = &colorAtt;
			passDesc.depthStencilAttachment = target.HasDepth ? &depthAtt : nullptr;

#ifdef FUNKE_PROFILER_ENABLED
			GpuTimer::FrameSlots gpuTimerSlots;
			wgpu::PassTimestampWrites tsWrites{};
			if (m_GpuTimer) {
				gpuTimerSlots = m_GpuTimer->BeginFrameWrites();
				if (gpuTimerSlots.Valid) {
					tsWrites.querySet                  = gpuTimerSlots.QuerySet;
					tsWrites.beginningOfPassWriteIndex = gpuTimerSlots.BeginningOfPassWriteIndex;
					tsWrites.endOfPassWriteIndex       = gpuTimerSlots.EndOfPassWriteIndex;
					passDesc.timestampWrites = &tsWrites;
				}
			}
#endif

			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
			WebGPUBackend::ApplyCachedViewportToPass(pass);

			pass.SetPipeline(pipeline);
			wgpu::RenderPipeline boundPipeline = pipeline;
			pass.SetVertexBuffer(0, WebGPUSpriteResources::GetQuadVertexBuffer());
			pass.SetVertexBuffer(1, g_InstanceBuffer);
			pass.SetIndexBuffer(WebGPUSpriteResources::GetQuadIndexBuffer(pipelineMode),
				wgpu::IndexFormat::Uint16);

			// When HasBindlessTextures() becomes true, replace this loop with a single DrawIndexed(n) — see WebGPUBackend::HasBindlessTextures().
			if (WebGPUBackend::HasBindlessTextures()) {
				// Bindless path is not yet implemented — fallback warning below.
				FNK_CORE_WARN_TAG("Renderer2D",
					"HasBindlessTextures returned true but the bindless submit "
					"path is not implemented. Falling back to per-texture-run.");
			}
			const TextureHandle defaultTexture = TextureManager::GetDefaultTexture(DefaultTexture::Square);
			auto resolveHandle = [&](TextureHandle h) {
				return TextureManager::IsValid(h) ? h : defaultTexture;
			};
			auto resolveMaskHandle = [&](const Instance44& inst) {
				return inst.HasTextureMask && TextureManager::IsValid(inst.MaskTextureHandle)
					? inst.MaskTextureHandle
					: defaultTexture;
			};
			const std::uint32_t indexCount = WebGPUSpriteResources::GetQuadIndexCount(pipelineMode);
			// Wireframe debug view keeps the standard pipeline for every sprite.
			const bool anyCustom = m_ViewOptions.CustomShaders && !wireframePass && g_CustomSprites && std::any_of(
				g_InstancesScratch.begin() + static_cast<std::ptrdiff_t>(firstInstance),
				g_InstancesScratch.begin() + static_cast<std::ptrdiff_t>(endInstance), [](const Instance44& instance) { return instance.Material != 0; });
			if (anyCustom) {
				g_CustomSprites->WriteGlobals(CustomMaterialBindings::MakeGlobals(glm::mat4(1.0f), vp, glm::vec3(0.0f), target.Width, target.Height));
			}

			static const bool cacheMaterials = [] {
				const char* disabled = std::getenv("FUNKE_DISABLE_SPRITE_PASS_CACHE");
				return !disabled || std::strcmp(disabled, "1") != 0;
			}();
			// Materials cannot mutate inside this pass; discard resolved GPU state before the next view or frame.
			std::array<std::byte, 4096> materialScratch;
			std::pmr::monotonic_buffer_resource materialMemory(materialScratch.data(), materialScratch.size());
			std::pmr::unordered_map<uint64_t, CustomSpriteDrawer::Draw> resolvedMaterials{ &materialMemory };
			static const bool referenceSubmit = [] {
				const char* value = std::getenv("FUNKE_REFERENCE_SPRITE_SUBMIT");
				return value && std::strcmp(value, "1") == 0;
			}();
			g_SpriteDraws.clear();
			wgpu::BindGroup previousGroup;
			TextureHandle previousTexture{}, previousMask{};
			// 2D meshes switch vertex buffers mid-pass, which the cached sprite bundles can't express.
			const bool anyMesh = Mesh2DRenderer::HasDraws() && std::any_of(
				g_InstancesScratch.begin() + static_cast<std::ptrdiff_t>(firstInstance),
				g_InstancesScratch.begin() + static_cast<std::ptrdiff_t>(endInstance), [](const Instance44& instance) { return instance.Mesh2DDraw != 0; });
			bool directSubmit = referenceSubmit || anyMesh;
			bool quadBuffersBound = true;
			size_t i = firstInstance;
			while (i < endInstance) {
				const TextureHandle runHandle = resolveHandle(g_TexturesScratch[i]);
				const TextureHandle runMaskHandle = resolveMaskHandle(g_InstancesScratch[i]);
				const uint64_t runMaterial = anyCustom ? g_InstancesScratch[i].Material : 0;
				const uint32_t meshDraw = g_InstancesScratch[i].Mesh2DDraw;
				size_t runEnd = i + 1;
				while (meshDraw == 0 && runEnd < endInstance
					&& g_InstancesScratch[runEnd].Mesh2DDraw == 0
					&& (!anyCustom || g_InstancesScratch[runEnd].Material == runMaterial)
					&& resolveHandle(g_TexturesScratch[runEnd]).index == runHandle.index
					&& resolveHandle(g_TexturesScratch[runEnd]).generation == runHandle.generation
					&& resolveMaskHandle(g_InstancesScratch[runEnd]).index == runMaskHandle.index
					&& resolveMaskHandle(g_InstancesScratch[runEnd]).generation == runMaskHandle.generation)
				{
					++runEnd;
				}
				const uint32_t count = static_cast<uint32_t>(runEnd - i);
				if (i == firstInstance && runEnd == endInstance) directSubmit = true;

				wgpu::BindGroup bg = !referenceSubmit && previousGroup
					&& previousTexture == runHandle && previousMask == runMaskHandle
					? previousGroup : ResolveBindGroup(device, runHandle, runMaskHandle);
				if (!bg) {
					i = runEnd;
					continue;
				}
				if (!referenceSubmit) {
					previousGroup = bg;
					previousTexture = runHandle;
					previousMask = runMaskHandle;
				}
				CustomSpriteDrawer::Draw custom;
				const Material* material = runMaterial != 0 && !m_ViewOptions.DisabledShaders.empty()
					? MaterialLibrary::Get(runMaterial) : nullptr;
				if (runMaterial != 0 && (!material || m_ViewOptions.AllowsShader(material->Shader))) {
					if (cacheMaterials && (i != firstInstance || runEnd != endInstance)) {
						auto [resolved, inserted] = resolvedMaterials.try_emplace(runMaterial);
						if (inserted) resolved->second = g_CustomSprites->Resolve(
							runMaterial, ShaderTarget::Sprite2D, target.ColorFormat, target.HasDepth);
						custom = resolved->second;
					} else {
						custom = g_CustomSprites->Resolve(runMaterial, ShaderTarget::Sprite2D, target.ColorFormat, target.HasDepth);
					}
				}
				if (meshDraw != 0) {
					wgpu::RenderPipeline meshPipeline = Mesh2DRenderer::GetPipeline(target.ColorFormat, target.HasDepth, wireframePass);
					if (meshPipeline) {
						if (meshPipeline.Get() != boundPipeline.Get()) {
							pass.SetPipeline(meshPipeline);
							boundPipeline = meshPipeline;
						}
						pass.SetBindGroup(0, bg);
						Mesh2DRenderer::Draw(pass, meshDraw - 1);
						quadBuffersBound = false;
						++m_DrawCallsCount;
					}
					i = runEnd;
					continue;
				}
				if (!quadBuffersBound) {
					pass.SetVertexBuffer(0, WebGPUSpriteResources::GetQuadVertexBuffer());
					pass.SetIndexBuffer(WebGPUSpriteResources::GetQuadIndexBuffer(pipelineMode), wgpu::IndexFormat::Uint16);
					quadBuffersBound = true;
				}
				wgpu::RenderPipeline runPipeline = custom.Pipeline ? custom.Pipeline : pipeline;
				if (directSubmit) {
					if (runPipeline.Get() != boundPipeline.Get()) {
						pass.SetPipeline(runPipeline);
						boundPipeline = runPipeline;
					}
					if (custom.Pipeline) pass.SetBindGroup(1, custom.Group);
					pass.SetBindGroup(0, bg);
					pass.DrawIndexed(indexCount, count, 0, 0, static_cast<uint32_t>(i - uploadedBegin));
				} else {
					g_SpriteDraws.push_back({ runPipeline, bg, custom.Pipeline ? custom.Group : nullptr,
						count, static_cast<uint32_t>(i - uploadedBegin) });
				}
				++m_DrawCallsCount;
				// The editor's wireframe overlay redraws the same sprites as lines.
				if (!wireframePass) m_RenderedInstancesTotal += count;

				i = runEnd;
			}

			if (!referenceSubmit) {
				const SpriteDrawBundle::PassKey key{ WebGPUSpriteResources::GetQuadVertexBuffer(), g_InstanceBuffer,
					WebGPUSpriteResources::GetQuadIndexBuffer(pipelineMode), indexCount, target.ColorFormat,
					target.HasDepth ? wgpu::TextureFormat::Depth24PlusStencil8 : wgpu::TextureFormat::Undefined, target.SampleCount };
				bool reused = false;
				if (g_SpriteDrawBundleIndex < g_SpriteDrawBundles.size()) {
					reused = g_SpriteDrawBundles[g_SpriteDrawBundleIndex++].Submit(device, pass, key, g_SpriteDraws);
				} else {
					SpriteDrawBundle::Encode(pass, key, g_SpriteDraws);
				}
				FUNKE_PROFILE_VALUE("Renderer2D.DrawBundle", reused ? 1.0f : 0.0f);
				g_SpriteDraws.clear();
			}
			pass.End();
			g_InstanceSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();

#ifdef FUNKE_PROFILER_ENABLED
			if (m_GpuTimer && gpuTimerSlots.Valid) {
				m_GpuTimer->ResolveCurrentFrame(encoder);
			}
#endif
		};

		if (Mesh2DRenderer::HasDraws()) {
			Mesh2DRenderer::Upload(WebGPUBackend::GetDevice(), WebGPUBackend::GetQueue(),
				RenderApi::GetPolygonMode() == PolygonMode::Wireframe);
		}
		for (const SceneDraw& draw : sceneDraws) {
			if (windowLimit == 0 && draw.Begin != draw.End) {
				FNK_CORE_ERROR_TAG("Renderer2D", "GPU buffer limit cannot hold one sprite instance");
				spritePassFailed = true;
			}
			for (size_t begin = draw.Begin; begin < draw.End && !spritePassFailed;) {
				const size_t count = std::min(windowLimit - begin % windowLimit, draw.End - begin);
				renderSpriteWindow(begin, begin + count);
				begin += count;
			}
			if (spritePassFailed) {
				if (usePostProcess) WebGPUBackend::RestoreBoundTarget(callerSnap);
				finishTiming();
				return;
			}
			if (draw.HasText) {
				FUNKE_PROFILE_SCOPE("Renderer2D.WorldText");
				m_TextRenderer->RenderScene(*draw.Value, vp, viewportAABB);
			}
		}

		if (usePostProcess) {
			// MUST set viewport to sub-rect BEFORE Run so Blit clips to the letterbox sub-rect and leaves the surrounding bars black.
			uint32_t dstW = static_cast<uint32_t>(targetWidth);
			uint32_t dstH = static_cast<uint32_t>(targetHeight);
			if (aspectLocked) {
				RenderApi::SetViewport(
					mvp->GetOffsetX(), mvp->GetOffsetY(),
					mvp->GetWidth(),   mvp->GetHeight());
			}
			else {
				RenderApi::SetViewport(0, 0, targetWidth, targetHeight);
			}

			// Aspect-locked + effects: RunEffectPass does NOT apply the cached viewport, so route through a sub-rect FBO then Blit (which does).
			// HasEnabledEffect MUST mirror PostProcessor::Run's effect set — add new effects here or they smear in aspect-locked standalone builds.
			const bool needsEffectFbo = (aspectLocked || scaled) && hasEnabledEffect;

			// FXAA reads the scene at render resolution: straight into the target when nothing follows it,
			// otherwise into an intermediate the rest of the chain reads instead of the scene.
			const Framebuffer* sceneSource = sceneFbo;
			for (const auto& effect : sceneEffects) {
				const Framebuffer* result = effect.Render(scenes, vp, viewportAABB, *sceneSource);
				if (result && result->IsValid() && result->GetWidth() == fboWidth && result->GetHeight() == fboHeight) {
					sceneSource = result;
				}
			}
			bool antiAliasedToTarget = false;
			if (antiAlias) {
				const AntiAliasingQualityLevel aaQuality = m_GraphicsSettings.AntiAliasingQuality;
				if (!hasEnabledEffect && !scaled) {
					antiAliasedToTarget = m_PostProcessor.RunAntiAliasing(*sceneSource,
						callerInfo.ColorView, callerInfo.ColorFormat, aaQuality, true);
				}
				else if (const Framebuffer* antiAliasFbo = m_AntiAliasTargets.Acquire({ fboWidth, fboHeight })) {
					const auto aaLook = WebGPUBackend::LookupFramebufferByFboId(antiAliasFbo->GetBackendId());
					if (aaLook.Valid && m_PostProcessor.RunAntiAliasing(*sceneSource,
						aaLook.ColorView, aaLook.ColorFormat, aaQuality, false)) {
						sceneSource = antiAliasFbo;
					}
				}
			}

			const Framebuffer* effectFbo = needsEffectFbo ? m_PostProcessTargets.Acquire({ fboWidth, fboHeight }) : nullptr;

			if (antiAliasedToTarget) {
				// Done: FXAA wrote the target.
			}
			else if (effectFbo) {
				const auto outLook = WebGPUBackend::LookupFramebufferByFboId(
					effectFbo->GetBackendId());
				if (outLook.Valid) {
					uint32_t viewportX = 0, viewportY = 0, viewportWidth = callerInfo.Width, viewportHeight = callerInfo.Height;
					WebGPUBackend::GetCachedViewport(viewportX, viewportY, viewportWidth, viewportHeight);
					RenderApi::SetViewport(0, 0, fboWidth, fboHeight);
					m_PostProcessor.Run(*sceneSource,
						outLook.ColorView,
						outLook.ColorFormat,
						static_cast<uint32_t>(fboWidth), static_cast<uint32_t>(fboHeight),
						ppSettings,
						m_GraphicsSettings.PostProcessingQuality,
						true);
					RenderApi::SetViewport(viewportX, viewportY, viewportWidth, viewportHeight);
					m_PostProcessor.Blit(*effectFbo,
						callerInfo.ColorView,
						callerInfo.ColorFormat,
						callerInfo.Width,
						callerInfo.Height,
						m_GraphicsSettings.UpscaleFilter);
				}
				else {
					m_PostProcessor.Blit(*sceneSource,
						callerInfo.ColorView,
						callerInfo.ColorFormat,
						callerInfo.Width, callerInfo.Height,
						m_GraphicsSettings.UpscaleFilter);
				}
			}
			else if (needsEffectFbo) {
				m_PostProcessor.Blit(*sceneSource,
					callerInfo.ColorView,
					callerInfo.ColorFormat,
					callerInfo.Width, callerInfo.Height,
					m_GraphicsSettings.UpscaleFilter);
			}
			else if (hasEnabledEffect) {
				m_PostProcessor.Run(*sceneSource,
					callerInfo.ColorView,
					callerInfo.ColorFormat,
					dstW, dstH,
					ppSettings,
					m_GraphicsSettings.PostProcessingQuality);
			}
			else {
				m_PostProcessor.Blit(*sceneSource,
					callerInfo.ColorView,
					callerInfo.ColorFormat,
					callerInfo.Width, callerInfo.Height,
					m_GraphicsSettings.UpscaleFilter);
			}
			WebGPUBackend::RestoreBoundTarget(callerSnap);
		}

		// Use callerInfo (NOT target): after PP redirect, target is the intermediate FBO, not the swap chain.
		if (callerInfo.IsSwapChain) {
			WebGPUBackend::MarkSwapChainRendered();
		}
		finishTiming();
	}

	void Renderer2D::RenderScenes() {
	}

	void Renderer2D::CollectAndRenderInstances(Scene& /*scene*/,
		const glm::mat4& /*vp*/, const AABB& /*viewportAABB*/)
	{
	}

	uint32_t Renderer2D::RegisterInstanceContributor(InstanceContributor contributor) {
		if (!contributor) return 0;
		const uint32_t token = g_NextInstanceContributorToken++;
		if (g_NextInstanceContributorToken == 0) {
			g_NextInstanceContributorToken = 1;
		}
		g_InstanceContributors.emplace_back(token, std::move(contributor));
		return token;
	}

	void Renderer2D::UnregisterInstanceContributor(uint32_t token) {
		std::erase_if(g_InstanceContributors,
			[token](const auto& entry) { return entry.first == token; });
	}

	uint32_t Renderer2D::RegisterSceneEffect(SceneEffect effect) {
		if (!effect.IsActive || !effect.Render) return 0;
		const uint32_t token = g_NextSceneEffectToken++;
		if (g_NextSceneEffectToken == 0) g_NextSceneEffectToken = 1;
		g_SceneEffects.emplace_back(token, std::move(effect));
		return token;
	}

	void Renderer2D::UnregisterSceneEffect(uint32_t token) {
		std::erase_if(g_SceneEffects, [token](const auto& entry) { return entry.first == token; });
	}

}  // namespace Funke
