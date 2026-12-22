#pragma once
#include "Core/Export.hpp"
#include "Assets/AssetGuid.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/ImageData.hpp"
#include "Graphics/Filter.hpp"
#include "Graphics/Wrap.hpp"
#include "Serialization/FileStamp.hpp"

#include <glm/glm.hpp>

#include <chrono>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace Funke {
	struct SkinnedMeshData;

	struct MeshSubmesh {
		uint32_t FirstIndex = 0;
		uint32_t IndexCount = 0;
		uint32_t MaterialIndex = 0;
	};
	struct ImportedMeshTexture {
		std::shared_ptr<const ImageData> Image;
		Filter Filtering = Filter::Trilinear;
		Wrap WrapU = Wrap::Repeat;
		Wrap WrapV = Wrap::Repeat;
	};
	struct ImportedMeshMaterial {
		std::string Name;
		std::string Key; // Stable unique-name key, or source index when no unambiguous name exists.
		Material Surface;
		// Base color, normal, metallic/roughness, emissive, occlusion; -1 = no texture.
		std::array<int32_t, 5> Textures{ -1, -1, -1, -1, -1 };
	};

	// Geometry of a mesh asset in its authored units, with its object-space bounds.
	struct FUNKE_API MeshAsset {
		PrimitiveMeshData Data;
		std::vector<MeshSubmesh> Submeshes;
		std::vector<ImportedMeshMaterial> Materials;
		std::vector<ImportedMeshTexture> Textures;
		glm::vec3 BoundsMin{ 0.0f };
		glm::vec3 BoundsMax{ 0.0f };
		// Skeleton, bind pose and clips of an animated model (glTF or FBX). Null for static meshes.
		std::shared_ptr<const SkinnedMeshData> Skin;
		// Unique per load, so GPU buffers and physics shapes built from Data can tell a reload apart.
		uint32_t Revision = 0;
		// Captured while reading, so asynchronous publication preserves external-buffer reload tracking.
		std::unordered_map<std::string, FileStamp> SourceDependencies;
	};

	inline constexpr const char* k_ObjMeshExtension = ".obj";

	// .obj, .fbx, .gltf, .glb (lower-case extension with dot).
	FUNKE_API bool IsMeshFileExtension(std::string_view extension);

	// Wavefront OBJ: v/vt/vn/f, triangulated polygons, negative indices, all objects and groups merged.
	// Missing normals follow smoothing groups. V is flipped to the engine's top-left origin.
	FUNKE_API bool ParseObjMesh(std::string_view text, PrimitiveMeshData& outMesh, std::string* outError = nullptr);

	// Smooth per-vertex normals from the triangles (area weighted); vertices on no triangle point up.
	FUNKE_API void RecalculateNormals(PrimitiveMeshData& mesh);

	// Shared mesh assets by GUID (main thread), loaded on first use.
	class FUNKE_API MeshLibrary {
	public:
		MeshLibrary() = delete;
		// Successfully loaded cache entries; does not load or retain assets. Main thread.
		static size_t GetLoadedCount();

		// nullptr for 0, unknown GUIDs, unreadable files (retried at most once per second) and runtime meshes without triangles.
		// Borrowed until invalidation, Clear, or a later end-of-frame purge after the mesh stops being accessed.
		static const MeshAsset* Get(uint64_t guid);
		static const MeshAsset* FindLoaded(uint64_t guid);
        // Diagnostics: inspect without loading or extending cache lifetime. Main thread.
        static const MeshAsset* PeekLoaded(uint64_t guid);
		// Loads the ones that are not cached yet in parallel, so a scene does not parse its models one after another.
		// Duplicates, zeros and runtime meshes are skipped; a file that fails is left to Get.
		static void Preload(std::span<const uint64_t> guids);
		static const MeshAsset* StoreLoadedAsset(uint64_t guid, const std::string& path, MeshAsset&& asset);

		static bool LoadFromFile(const std::string& path, PrimitiveMeshData& outMesh);
		// Also fills MeshAsset::Skin for animated models. Bounds and revision are left to the caller.
		static bool LoadAssetFromFile(const std::string& path, MeshAsset& outAsset);

		static void Invalidate(uint64_t guid);
		// Re-reads cached meshes whose file changed outside the engine; returns how many were reloaded.
		static size_t ReloadChangedFromDisk();
		// Call once after all frame consumers finish; meshes accessed since the previous purge are retained.
		static size_t PurgeUnused(std::chrono::milliseconds maxIdle = std::chrono::seconds(2));
		// Drops file-backed meshes; runtime meshes stay alive until destroyed.
		static void Clear();

		// In-memory mesh owned by code (e.g. a script); starts empty. Each SetRuntimeData bumps the revision so renderers re-upload.
		static uint64_t CreateRuntime();
		// False for GUIDs that are not live runtime meshes, or indices pointing past the vertex array.
		static bool SetRuntimeData(uint64_t guid, PrimitiveMeshData&& data);
		// Same from flat streams (xyz, xyz, uv; normals/uvs may be null, missing normals are recalculated), written into the
		// mesh's existing storage in one pass: no reallocation once it has grown. On false the mesh is unchanged.
		static bool WriteRuntimeData(uint64_t guid, const float* positions, const float* normals, const float* uvs, size_t vertexCount,
			const uint32_t* indices, size_t indexCount);
		static bool DestroyRuntime(uint64_t guid);
		static void DestroyAllRuntime();
		static bool IsLiveRuntime(uint64_t guid);
		static size_t RuntimeCount();
	};

}
