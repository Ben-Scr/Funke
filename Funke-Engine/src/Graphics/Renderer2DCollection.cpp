#include "pch.hpp"
#include "Graphics/Renderer2DCollection.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/TerrainRenderer2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Collections/Viewport.hpp"
#include "Core/Log.hpp"
#include "Graphics/Mesh2DRenderer.hpp"
#include "Graphics/DynamicRenderData.hpp"
#include "Graphics/ParticleQualityPolicy.hpp"
#include "Graphics/StaticRenderData.hpp"
#include "Graphics/SpriteQuad.hpp"
#include "Graphics/SpriteResources.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Math/Trigonometry.hpp"
#include "Scene/Scene.hpp"
#include "Profiling/Profiler.hpp"
#include "Jobs/JobSystem.hpp"
#include "Jobs/ParallelFor.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Funke {
	namespace {
		// Per-frame CPU scratch (persistent so the heap doesn't churn).
		// A scene's collected instances stay where they were emitted: one list per parallel collect chunk (in
		// candidate order, so concatenating them keeps draw order) plus one for the serial sources. The draw list
		// points into them in sort order, so a 130-byte Instance44 is written once and read once by the encoder.
		inline uint64_t PackSortKey(const Instance44& inst) {
			// XOR 0x8000 biases signed→unsigned for sorting; addition would be signed-overflow UB near INT16_MAX.
			const uint16_t orderBiased = static_cast<uint16_t>(inst.SortingOrder) ^ uint16_t(0x8000);
			return (static_cast<uint64_t>(inst.SortingLayer) << 48)
				 | (static_cast<uint64_t>(orderBiased)       << 32)
				 | static_cast<uint64_t>(inst.DrawIndex);
		}

		struct RadixItem {
			uint64_t Key;
			const Instance44* Item;
		};

		// alignas(64) keeps each chunk on its own cache lines: chunks are filled by different workers. Keys are built
		// next to the instances (Items is reserved for the whole chunk, so the pointers stay valid); Missing holds
		// candidates whose render cache did not exist yet, which the serial pass creates afterwards.
		struct alignas(64) CollectChunk {
			std::vector<Instance44> Items;
			std::vector<RadixItem> Keys;
			std::vector<uint32_t> Missing;
			char Padding[2 * 64 - sizeof(std::vector<Instance44>) - sizeof(std::vector<RadixItem>) - sizeof(std::vector<uint32_t>)];
		};
		struct SceneCollect {
			std::vector<CollectChunk> Chunks;
			size_t ChunkCount = 0;
			std::vector<Instance44> Extras;
		};
		std::vector<SceneCollect>        g_SceneCollect;

		std::vector<std::pair<uint32_t, Renderer2D::InstanceContributor>> g_InstanceContributors;
		std::vector<std::pair<uint32_t, Renderer2D::SurfaceTagSource>> g_SurfaceTagSources;
		uint32_t g_NextSurfaceTagSourceToken = 1;
		uint32_t g_NextInstanceContributorToken = 1;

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

		void OnSpriteRendererDestroyed(entt::registry& registry, EntityHandle entity) {
			if (registry.all_of<DynamicRenderData>(entity)) {
				registry.remove<DynamicRenderData>(entity);
			}
		}

		std::unordered_set<entt::registry*> g_DynamicRenderDataObservedRegistries;

		constexpr size_t k_ParallelCollectGrain = 2048;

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
			uint32_t drawIndex,
			const Renderer2DDetail::SurfaceTagReader& surfaceTags,
			EntityHandle entity)
		{
			outInstances.emplace_back(
				cache.Quad.Center,
				cache.Quad.Size,
				transform.Rotation,
				sprite.Color,
				sprite.GetRenderTexture(),
				sprite.SortingOrder,
				sprite.SortingLayer,
				drawIndex);
			outInstances.back().Material = sprite.Material;
			outInstances.back().UvRect = cache.Geometry.Uv;
			surfaceTags.Apply(entity, outInstances.back());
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
			const Renderer2DDetail::SurfaceTagReader& surfaceTags,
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
			EmitSpriteInstance(outInstances, transform, sprite, cache, entry.DrawIndex, surfaceTags, entry.Entity);
		}

		void CollectStaticSpriteInstances(Scene& scene,
			StaticSpriteGrid& grid,
			const AABB& viewportAABB,
			const Renderer2DDetail::SurfaceTagReader& surfaceTags,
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
					AppendStaticSpriteInstance(scene, grid, i, viewportAABB, surfaceTags, outInstances);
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
							AppendStaticSpriteInstance(scene, grid, entryIndex, viewportAABB, surfaceTags, outInstances);
						}
					}
				}
			}
			else {
				for (uint32_t i = 0; i < static_cast<uint32_t>(grid.Entries.size()); ++i) {
					AppendStaticSpriteInstance(scene, grid, i, viewportAABB, surfaceTags, outInstances);
				}
			}

			for (uint32_t entryIndex : grid.OverflowEntries) {
				AppendStaticSpriteInstance(scene, grid, entryIndex, viewportAABB, surfaceTags, outInstances);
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
		void CollectTerrainInstances(Scene& scene, const AABB& viewportAABB,
			const Renderer2DDetail::SurfaceTagReader& surfaceTags, std::vector<Instance44>& outInstances) {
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
				const uint32_t surfaceTag = surfaceTags(entity);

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
					instance.SurfaceTag = surfaceTag;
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
			SceneCollect& out,
			ParticleQualityLevel particleQuality)
		{
			FUNKE_PROFILE_SCOPE("Renderer2D.Collect");
			out.ChunkCount = 0;
			out.Extras.clear();
			std::vector<Instance44>& outInstances = out.Extras;
			auto& registry = scene.GetRegistry();
			Renderer2DDetail::SurfaceTagReader::Prepare(scene);
			const Renderer2DDetail::SurfaceTagReader surfaceTags(scene);
			EnsureDynamicCacheObserver(registry);
			StaticSpriteGrid* staticGrid = nullptr;
			if (registry.view<StaticTag>().size() > 0) {
				staticGrid = &ResolveStaticSpriteGrid(scene);
			}

			// Owning group: no other site groups these two components — overlapping ownership would assert at startup.
			auto group = registry.group<Transform2DComponent, SpriteRendererComponent>(
				entt::get<>, entt::exclude<DisabledTag, StaticTag>);
			const size_t dynamicHint = group.size();

			// Hoisted out of the per-entity loop: the filter flag and the cache storage are the same for every sprite.
			const bool hideFilter = EditorVisibility::IsFilterActive();
			auto& dynamicCache = registry.storage<DynamicRenderData>();
			// Without a static grid or the editor's hide filter every group member is drawn with its group position
			// as draw index, so the parallel pass reads the group directly instead of a serial candidate list.
			const bool direct = !staticGrid && !hideFilter;
			g_DynamicCandidates.clear();
			if (!direct) {
				g_DynamicCandidates.reserve(dynamicHint);
				uint32_t dynamicDrawIndex = 0;
				for (auto entity : group) {
					uint32_t currentDrawIndex = dynamicDrawIndex++;
					if (hideFilter && registry.all_of<EditorHiddenTag>(entity)) continue;
					if (staticGrid) {
						auto drawIndexIt = staticGrid->DrawIndices.find(static_cast<uint32_t>(entity));
						if (drawIndexIt != staticGrid->DrawIndices.end()) {
							currentDrawIndex = drawIndexIt->second;
						}
					}
					// Pre-emplace to avoid sparse-set resize races in the parallel pass.
					if (!dynamicCache.contains(entity)) {
						dynamicCache.emplace(entity);
					}
					g_DynamicCandidates.push_back({ entity, currentDrawIndex });
				}
			}
			const size_t candidateCount = direct ? dynamicHint : g_DynamicCandidates.size();
			auto candidate = [&](size_t i) -> DynamicCandidate {
				return direct ? DynamicCandidate{ group[i], static_cast<uint32_t>(i) } : g_DynamicCandidates[i];
			};
			const bool useParallel = candidateCount >= Renderer2DDetail::k_ParallelCollectMinCandidates
				&& JobSystem::IsInitialized()
				&& JobSystem::CanParallelize(ParallelWorkload::Rendering2D);

			if (useParallel) {
				// One output list per chunk (ParallelFor cuts fixed ranges of k_ParallelCollectGrain from 0), so the
				// concatenation is in candidate order whichever worker ran which chunk.
				const size_t chunkCount = (candidateCount + k_ParallelCollectGrain - 1) / k_ParallelCollectGrain;
				if (out.Chunks.size() < chunkCount) out.Chunks.resize(chunkCount);
				for (size_t c = 0; c < chunkCount; ++c) {
					out.Chunks[c].Items.clear();
					out.Chunks[c].Keys.clear();
					out.Chunks[c].Missing.clear();
				}
				out.ChunkCount = chunkCount;

				ParallelFor(0, candidateCount, [&](size_t lo, size_t hi) {
					CollectChunk& chunk = out.Chunks[lo / k_ParallelCollectGrain];
					chunk.Items.reserve(hi - lo);
					chunk.Keys.reserve(hi - lo);
					for (size_t i = lo; i < hi; ++i) {
						const DynamicCandidate cand = candidate(i);
						// Read-only here: a new sprite's cache is created after the pass (emplacing would race).
						if (!dynamicCache.contains(cand.Entity)) {
							chunk.Missing.push_back(static_cast<uint32_t>(i));
							continue;
						}
						const auto& t = group.get<Transform2DComponent>(cand.Entity);
						const auto& spr = group.get<SpriteRendererComponent>(cand.Entity);
						DynamicRenderData& cache = dynamicCache.get(cand.Entity);
						if (!AABB::Intersects(viewportAABB, RefreshSpriteCache(cache, t, spr))) {
							continue;
						}
						EmitSpriteInstance(chunk.Items, t, spr, cache, cand.DrawIndex, surfaceTags, cand.Entity);
						chunk.Keys.push_back({ PackSortKey(chunk.Items.back()), &chunk.Items.back() });
					}
				}, k_ParallelCollectGrain);

				// Sprites seen for the first time: their draw indices are out of order here, the sort puts them right.
				for (size_t c = 0; c < chunkCount; ++c) {
					for (uint32_t i : out.Chunks[c].Missing) {
						const DynamicCandidate cand = candidate(i);
						const auto& t = group.get<Transform2DComponent>(cand.Entity);
						const auto& spr = group.get<SpriteRendererComponent>(cand.Entity);
						DynamicRenderData& cache = dynamicCache.emplace(cand.Entity);
						if (!AABB::Intersects(viewportAABB, RefreshSpriteCache(cache, t, spr))) continue;
						EmitSpriteInstance(outInstances, t, spr, cache, cand.DrawIndex, surfaceTags, cand.Entity);
					}
				}
			} else {
				// Owning groups keep both components in draw order. Walk them together
				// without sparse lookups unless visibility or static ordering needs remapping.
				auto emit = [&](EntityHandle entity, const Transform2DComponent& t,
					const SpriteRendererComponent& sprite, uint32_t drawIndex) {
					DynamicRenderData& cache = dynamicCache.contains(entity)
						? dynamicCache.get(entity) : dynamicCache.emplace(entity);
					if (AABB::Intersects(viewportAABB, RefreshSpriteCache(cache, t, sprite)))
						EmitSpriteInstance(outInstances, t, sprite, cache, drawIndex, surfaceTags, entity);
				};
				if (direct) {
					uint32_t drawIndex = 0;
					for (auto [entity, t, sprite] : group.each())
						emit(entity, t, sprite, drawIndex++);
				} else {
					for (const auto& cand : g_DynamicCandidates)
						emit(cand.Entity, group.get<Transform2DComponent>(cand.Entity),
							group.get<SpriteRendererComponent>(cand.Entity), cand.DrawIndex);
				}
			}

			if (staticGrid) {
				CollectStaticSpriteInstances(scene, *staticGrid, viewportAABB, surfaceTags, outInstances);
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
					surfaceTags.Apply(entity, outInstances.back());
				}
			}

			CollectTerrainInstances(scene, viewportAABB, surfaceTags, outInstances);
			Mesh2DRenderer::Collect(scene, viewportAABB, outInstances);

			for (const auto& [token, contributor] : g_InstanceContributors) {
				(void)token;
				if (contributor) {
					contributor(scene, viewportAABB, outInstances);
				}
			}

			size_t total = outInstances.size();
			for (size_t c = 0; c < out.ChunkCount; ++c) total += out.Chunks[c].Items.size();
			return total;
		}

		std::vector<RadixItem> g_RadixA;
		std::vector<RadixItem> g_RadixB;
		constexpr size_t k_RadixSortMinElements = 512;

		// Appends a scene's collected instances to the draw list as pointers in sort order: the instances themselves
		// never move (copying the 130-byte Instance44s into sorted order was the biggest cost with 100k sprites).
		void AppendSortedInstances(const SceneCollect& collect, size_t n, std::vector<const Instance44*>& drawList) {
			const size_t base = drawList.size();
			drawList.resize(base + n);
			if (n == 0) return;
			FUNKE_PROFILE_SCOPE("Renderer2D.Sort");

			g_RadixA.resize(n);
			size_t k = 0;
			for (size_t c = 0; c < collect.ChunkCount; ++c) {
				const std::vector<RadixItem>& keys = collect.Chunks[c].Keys;
				if (!keys.empty()) std::memcpy(g_RadixA.data() + k, keys.data(), keys.size() * sizeof(RadixItem));
				k += keys.size();
			}
			for (const Instance44& instance : collect.Extras) g_RadixA[k++] = { PackSortKey(instance), &instance };

			// Scene iteration can be in either direction. Check order before building histograms.
			const Instance44** out = drawList.data() + base;
			const auto byKey = [](const RadixItem& a, const RadixItem& b) { return a.Key < b.Key; };
			if (g_RadixA.front().Key <= g_RadixA.back().Key) {
				if (std::is_sorted(g_RadixA.begin(), g_RadixA.end(), byKey)) {
					for (size_t i = 0; i < n; ++i) out[i] = g_RadixA[i].Item;
					return;
				}
			}
			else {
				size_t i = 1;
				while (i < n && g_RadixA[i - 1].Key > g_RadixA[i].Key) ++i;
				if (i == n) {
					for (size_t j = 0; j < n; ++j) out[j] = g_RadixA[n - 1 - j].Item;
					return;
				}
			}
			if (n < k_RadixSortMinElements) {
				std::sort(g_RadixA.begin(), g_RadixA.end(), byKey);
				for (size_t i = 0; i < n; ++i) out[i] = g_RadixA[i].Item;
				return;
			}

			// Stable sorting only needs the order and layer histograms when
			// collection already produced ascending draw indices.
			static uint32_t counts[7][256];
			std::memset(counts + 4, 0, 3 * sizeof(counts[0]));
			bool drawIndexAscending = true;
			uint32_t previousDrawIndex = 0;
			for (const RadixItem& item : g_RadixA) {
				for (int b = 4; b < 7; ++b) ++counts[b][(item.Key >> (b * 8)) & 0xFF];
				const uint32_t drawIndex = static_cast<uint32_t>(item.Key);
				drawIndexAscending &= drawIndex >= previousDrawIndex;
				previousDrawIndex = drawIndex;
			}
			if (!drawIndexAscending) {
				std::memset(counts, 0, 4 * sizeof(counts[0]));
				for (const RadixItem& item : g_RadixA)
					for (int b = 0; b < 4; ++b) ++counts[b][(item.Key >> (b * 8)) & 0xFF];
			}

			g_RadixB.resize(n);
			RadixItem* src = g_RadixA.data();
			RadixItem* dst = g_RadixB.data();
			for (int b = drawIndexAscending ? 4 : 0; b < 7; ++b) {
				uint32_t* c = counts[b];
				const uint32_t firstBin = static_cast<uint32_t>((src[0].Key >> (b * 8)) & 0xFF);
				if (c[firstBin] == n) continue;   // every key has this byte: the pass would not move anything
				uint32_t sum = 0;
				for (int bin = 0; bin < 256; ++bin) {
					const uint32_t count = c[bin];
					c[bin] = sum;
					sum += count;
				}
				const int shift = b * 8;
				for (size_t i = 0; i < n; ++i) {
					const RadixItem item = src[i];
					dst[c[(item.Key >> shift) & 0xFF]++] = item;
				}
				std::swap(src, dst);
			}
			for (size_t i = 0; i < n; ++i) out[i] = src[i].Item;
		}
	}

	void Renderer2DDetail::AppendSceneInstances(Scene& scene, const AABB& viewportAABB, size_t sceneIndex,
		ParticleQualityLevel particleQuality, std::vector<const Instance44*>& drawList) {
		// Moving a SceneCollect preserves the item buffers referenced by earlier draws.
		if (g_SceneCollect.size() <= sceneIndex) g_SceneCollect.resize(sceneIndex + 1);
		SceneCollect& collect = g_SceneCollect[sceneIndex];
		const size_t sceneCount = CollectSpriteInstances(scene, viewportAABB, collect, particleQuality);
		AppendSortedInstances(collect, sceneCount, drawList);
	}

	void Renderer2DDetail::ClearCollectionCache(const Scene* scene) {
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

	uint32_t Renderer2D::RegisterInstanceContributor(InstanceContributor contributor) {
		if (!contributor) return 0;
		const uint32_t token = g_NextInstanceContributorToken++;
		if (g_NextInstanceContributorToken == 0) {
			g_NextInstanceContributorToken = 1;
		}
		g_InstanceContributors.emplace_back(token, std::move(contributor));
		return token;
	}

	uint32_t Renderer2D::AddTextureMask(const SpriteTextureMask& mask) {
		auto& masks = WebGPUSpriteResources::WorldTextureMasks();
		masks.push_back(mask);
		return static_cast<uint32_t>(masks.size());
	}

	void Renderer2D::UnregisterInstanceContributor(uint32_t token) {
		std::erase_if(g_InstanceContributors,
			[token](const auto& entry) { return entry.first == token; });
	}

	Renderer2DDetail::SurfaceTagReader::SurfaceTagReader(const Scene& scene) {
		if (g_SurfaceTagSources.empty()) return;
		const Renderer2D::SurfaceTagSource& source = g_SurfaceTagSources.back().second;
		const entt::sparse_set* storage = scene.GetRegistry().storage(source.ComponentType);
		if (!storage || storage->empty()) return;
		m_Storage = storage;
		m_Read = source.Read;
		m_ReadNormalMap = source.ReadNormalMap;
	}

	void Renderer2DDetail::SurfaceTagReader::Prepare(Scene& scene) {
		if (!g_SurfaceTagSources.empty() && g_SurfaceTagSources.back().second.Prepare) g_SurfaceTagSources.back().second.Prepare(scene);
	}

	uint32_t Renderer2D::RegisterSurfaceTagSource(SurfaceTagSource source) {
		if (!source.Read) return 0;
		const uint32_t token = g_NextSurfaceTagSourceToken++;
		if (g_NextSurfaceTagSourceToken == 0) g_NextSurfaceTagSourceToken = 1;
		g_SurfaceTagSources.emplace_back(token, source);
		return token;
	}

	void Renderer2D::UnregisterSurfaceTagSource(uint32_t token) {
		std::erase_if(g_SurfaceTagSources, [token](const auto& entry) { return entry.first == token; });
	}

	uint32_t Renderer2D::GetSurfaceTag(const Scene& scene, EntityHandle entity) {
		return Renderer2DDetail::SurfaceTagReader(scene)(entity);
	}
} // namespace Funke
