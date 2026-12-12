#include "pch.hpp"
#include "Graphics/Mesh2D.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <unordered_map>

namespace Funke {

	namespace {
		std::unordered_map<uint64_t, Mesh2DData>& Meshes() {
			static std::unordered_map<uint64_t, Mesh2DData> s_Meshes;
			return s_Meshes;
		}

		uint32_t NextRevision() {
			static uint32_t s_Revision = 0;
			return ++s_Revision;
		}
	}

	uint64_t Mesh2DLibrary::Create() {
		static uint64_t s_NextId = 0;
		const uint64_t id = k_RuntimeMesh2DIdBase | (++s_NextId & 0x0000FFFFFFFFFFFFULL);
		Mesh2DData& mesh = Meshes()[id];
		mesh = Mesh2DData{};
		mesh.Revision = NextRevision();
		return id;
	}

	bool Mesh2DLibrary::SetData(uint64_t id, std::vector<Mesh2DVertex>&& vertices, std::vector<uint32_t>&& indices) {
		auto it = Meshes().find(id);
		if (it == Meshes().end()) return false;
		const size_t vertexCount = vertices.size();
		for (uint32_t index : indices) {
			if (index >= vertexCount) return false;
		}
		Mesh2DData& mesh = it->second;
		mesh.Vertices = std::move(vertices);
		mesh.Indices = std::move(indices);
		mesh.Indices.resize(mesh.Indices.size() / 3 * 3);
		mesh.BoundsMin = mesh.BoundsMax = Vec2{ 0.0f, 0.0f };
		if (!mesh.Vertices.empty()) {
			mesh.BoundsMin = mesh.BoundsMax = mesh.Vertices.front().Position;
			for (const Mesh2DVertex& v : mesh.Vertices) {
				mesh.BoundsMin = glm::min(mesh.BoundsMin, v.Position);
				mesh.BoundsMax = glm::max(mesh.BoundsMax, v.Position);
			}
		}
		mesh.Revision = NextRevision();
		return true;
	}

	const Mesh2DData* Mesh2DLibrary::Get(uint64_t id) {
		auto it = Meshes().find(id);
		return it != Meshes().end() ? &it->second : nullptr;
	}

	bool Mesh2DLibrary::IsLive(uint64_t id) {
		return Meshes().contains(id);
	}

	bool Mesh2DLibrary::Destroy(uint64_t id) {
		return Meshes().erase(id) != 0;
	}

	void Mesh2DLibrary::DestroyAll() {
		Meshes().clear();
	}

	size_t Mesh2DLibrary::Count() {
		return Meshes().size();
	}

}
