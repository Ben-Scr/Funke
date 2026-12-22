#include "pch.hpp"
#include "Graphics/MeshAsset.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Assets/AssetLoader.hpp"
#include "Graphics/FbxImporter.hpp"
#include "Graphics/GltfImporter.hpp"
#include "Graphics/ImageProcessing.hpp"
#include <sstream>
#include "Graphics/SkeletalAnimation.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"
#include "Utils/CharConv.hpp"
#include "../../../External/ufbx/ufbx.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	namespace {
		bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

		std::string_view NextToken(std::string_view& line) {
			size_t begin = 0;
			while (begin < line.size() && IsSpace(line[begin])) ++begin;
			size_t end = begin;
			while (end < line.size() && !IsSpace(line[end])) ++end;
			const std::string_view token = line.substr(begin, end - begin);
			line.remove_prefix(end);
			return token;
		}

		bool ParseFloat(std::string_view token, float& out) {
			if (!token.empty() && token.front() == '+') token.remove_prefix(1);
			const auto result = CharConv::ParseFloat(token.data(), token.data() + token.size(), out);
			return result.ec == std::errc() && result.ptr == token.data() + token.size();
		}

		constexpr int64_t k_NoIndex = -1;
		constexpr int64_t k_BadIndex = -2;

		bool ResolveExternalBufferPath(const std::filesystem::path& directory, const std::string& uri,
			std::string& out)
		{
			const std::filesystem::path relative = Path::FromUtf8(uri);
			if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
				return false;
			for (const auto& component : relative) {
				if (component == "..") return false;
			}

			std::error_code error;
			const std::filesystem::path base = std::filesystem::weakly_canonical(
				directory.empty() ? std::filesystem::path(".") : directory, error);
			if (error || base.empty()) return false;
			const std::filesystem::path candidate = std::filesystem::weakly_canonical(base / relative, error);
			if (error || candidate.empty()) return false;

			auto basePart = base.begin();
			auto candidatePart = candidate.begin();
			for (; basePart != base.end(); ++basePart, ++candidatePart) {
				if (candidatePart == candidate.end() || *candidatePart != *basePart) return false;
			}
			if (candidatePart == candidate.end()) return false;
			out = Path::ToUtf8(candidate);
			return true;
		}

		// 1-based or negative (relative to the current end) OBJ index -> 0-based.
		int64_t ResolveIndex(std::string_view token, size_t count) {
			if (token.empty()) return k_NoIndex;
			int64_t value = 0;
			const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
			if (result.ec != std::errc() || result.ptr != token.data() + token.size() || value == 0) return k_BadIndex;
			const int64_t resolved = value > 0 ? value - 1 : static_cast<int64_t>(count) + value;
			return resolved >= 0 && resolved < static_cast<int64_t>(count) ? resolved : k_BadIndex;
		}

		struct Corner {
			int64_t Position = k_NoIndex;
			int64_t Uv = k_NoIndex;
			int64_t Normal = k_NoIndex;
			uint64_t Smoothing = 0;
			bool operator==(const Corner&) const = default;
		};

		struct CornerHash {
			size_t operator()(const Corner& c) const noexcept {
				size_t hash = std::hash<int64_t>{}(c.Position);
				hash ^= std::hash<int64_t>{}(c.Uv) + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
				hash ^= std::hash<int64_t>{}(c.Normal) + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
				hash ^= std::hash<uint64_t>{}(c.Smoothing) + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
				return hash;
			}
		};

		// Corner -> index in insertion order. One flat table: a node per corner dominated the load time of large models.
		class CornerTable {
		public:
			explicit CornerTable(size_t expected) { Rehash(std::bit_ceil(std::max<size_t>(expected * 2, 64))); }

			std::pair<uint32_t, bool> TryAdd(const Corner& corner) {
				if ((m_Corners.size() + 1) * 2 > m_Slots.size()) Rehash(m_Slots.size() * 2);
				size_t slot = Slot(corner);
				for (; m_Slots[slot] != k_Empty; slot = (slot + 1) & (m_Slots.size() - 1)) {
					if (m_Corners[m_Slots[slot]] == corner) return { m_Slots[slot], false };
				}
				const auto index = static_cast<uint32_t>(m_Corners.size());
				m_Slots[slot] = index;
				m_Corners.push_back(corner);
				return { index, true };
			}
			size_t Size() const { return m_Corners.size(); }

		private:
			static constexpr uint32_t k_Empty = UINT32_MAX;

			// The multiplication mixes upwards, so the slot comes from the high bits.
			size_t Slot(const Corner& corner) const { return (CornerHash{}(corner) * 0x9e3779b97f4a7c15ull) >> m_Shift; }
			void Rehash(size_t slots) {
				m_Slots.assign(slots, k_Empty);
				m_Shift = 64 - std::countr_zero(slots);
				for (size_t i = 0; i < m_Corners.size(); ++i) {
					size_t slot = Slot(m_Corners[i]);
					while (m_Slots[slot] != k_Empty) slot = (slot + 1) & (slots - 1);
					m_Slots[slot] = static_cast<uint32_t>(i);
				}
			}

			std::vector<uint32_t> m_Slots;
			std::vector<Corner> m_Corners;
			int m_Shift = 0;
		};

		struct Entry {
			MeshAsset Value;
			std::string Path;
			std::unordered_map<std::string, FileStamp> Dependencies;
			bool Valid = false;
			bool Runtime = false;
			bool ReloadPending = false;
			std::chrono::steady_clock::time_point LastAttempt{};
			std::chrono::steady_clock::time_point LastUsed{};
			bool UsedSincePurge = false;
		};

		bool LoadMeshAsset(const std::string& path, MeshAsset& outAsset, std::unordered_map<std::string, FileStamp>* dependencies);

		std::unordered_map<uint64_t, Entry>& Entries() {
			static std::unordered_map<uint64_t, Entry> s_Entries;
			return s_Entries;
		}

		uint32_t NextRevision() {
			static uint32_t s_Revision = 0;
			return ++s_Revision;
		}

		void UpdateBounds(MeshAsset& asset) {
			if (asset.Data.Vertices.empty()) {
				asset.BoundsMin = asset.BoundsMax = glm::vec3(0.0f);
				return;
			}
			glm::vec3 minPoint(std::numeric_limits<float>::max());
			glm::vec3 maxPoint(std::numeric_limits<float>::lowest());
			for (const MeshVertex& v : asset.Data.Vertices) {
				const glm::vec3 p(v.Position[0], v.Position[1], v.Position[2]);
				minPoint = glm::min(minPoint, p);
				maxPoint = glm::max(maxPoint, p);
			}
			asset.BoundsMin = minPoint;
			asset.BoundsMax = maxPoint;
		}

		bool LoadEntry(uint64_t guid, Entry& entry) {
			entry.LastAttempt = std::chrono::steady_clock::now();
			const std::string path = AssetRegistry::ResolvePath(guid);
			if (!path.empty()) entry.Path = path;
			MeshAsset replacement;
			std::unordered_map<std::string, FileStamp> dependencies;
			entry.ReloadPending = entry.Path.empty() || !LoadMeshAsset(entry.Path, replacement, &dependencies);
			if (entry.ReloadPending) {
				// Keep working GPU geometry and dependencies while a multi-file export is incomplete.
				for (const auto& [dependency, stamp] : dependencies) entry.Dependencies[dependency] = stamp;
				return false;
			}
			UpdateBounds(replacement);
			replacement.Revision = NextRevision();
			entry.Value = std::move(replacement);
			entry.Dependencies = std::move(dependencies);
			entry.Valid = true;
			return true;
		}
	}

	struct ObjGroups {
		std::vector<std::pair<std::string, uint32_t>> Runs;
		std::vector<std::string> Libraries;
	};

	static std::string ObjArgument(std::string_view line) {
		const size_t first = line.find_first_not_of(" \t\r");
		if (first == std::string_view::npos) return {};
		line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
		if (line.size() >= 2 && line.front() == '"' && line.back() == '"') line = line.substr(1, line.size() - 2);
		return std::string(line);
	}

	static bool ObjLibraries(std::string_view line, ObjGroups& groups) {
		for (;;) {
			const size_t start = line.find_first_not_of(" \t\r");
			if (start == std::string_view::npos) return false;
			line.remove_prefix(start);
			// A quoted library has an explicit boundary. Otherwise keep spaces up to the .mtl suffix.
			size_t end = 0;
			if (line.front() == '"') {
				end = line.find('"', 1);
				if (end == std::string_view::npos) return false;
				++end;
			} else {
				do {
					end = line.find_first_of(" \t\r", end + 1);
				} while (end != std::string_view::npos && !line.substr(0, end).ends_with(".mtl")
					&& !line.substr(0, end).ends_with(".MTL"));
			}
			auto name = ObjArgument(line.substr(0, end));
			if (name.empty()) return false;
			groups.Libraries.push_back(std::move(name));
			if (end == std::string_view::npos || line.find_first_not_of(" \t\r", end) == std::string_view::npos) return true;
			line.remove_prefix(end);
		}
	}

	static bool ParseObjGeometry(std::string_view text, PrimitiveMeshData& outMesh, std::string* outError, ObjGroups* groups) {
		if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
		std::string material;
		outMesh = {};
		std::vector<glm::vec3> positions;
		std::vector<glm::vec2> uvs;
		std::vector<glm::vec3> normals;
		// A corner takes about 40 bytes of text.
		CornerTable vertexByCorner(std::min<size_t>(text.size() / 64, 1u << 20));
		// UV seams share generated normals within one smoothing group. Explicit normals always win.
		uint32_t smoothing = 1;
		CornerTable normalGroups(0);
		std::vector<uint32_t> vertexGroups;
		std::vector<uint32_t> polygon;
		std::vector<ufbx_vec3> points;
		std::vector<uint32_t> local, triangles;
		size_t lineNumber = 0;

		auto fail = [&](const std::string& message) {
			if (outError) *outError = "line " + std::to_string(lineNumber) + ": " + message;
			outMesh = {};
			return false;
		};

		while (!text.empty()) {
			++lineNumber;
			const size_t eol = text.find('\n');
			std::string_view line = text.substr(0, eol);
			text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1);
			if (const size_t comment = line.find('#'); comment != std::string_view::npos) line = line.substr(0, comment);

			const std::string_view keyword = NextToken(line);
			if (keyword == "v" || keyword == "vn") {
				glm::vec3 value(0.0f);
				for (int i = 0; i < 3; ++i) {
					if (!ParseFloat(NextToken(line), value[i])) return fail("expected three numbers after '" + std::string(keyword) + "'");
				}
				(keyword == "v" ? positions : normals).push_back(value);
			}
			else if (keyword == "vt") {
				glm::vec2 value(0.0f);
				if (!ParseFloat(NextToken(line), value.x)) return fail("expected a number after 'vt'");
				if (const std::string_view v = NextToken(line); !v.empty() && !ParseFloat(v, value.y)) return fail("invalid 'vt' value");
				uvs.push_back(value);
			}
			else if (groups && keyword == "mtllib") {
				if (!ObjLibraries(line, *groups)) return fail("expected a material library after 'mtllib'");
			}
			else if (groups && keyword == "usemtl") material = ObjArgument(line);
			else if (keyword == "s") {
				const auto group = NextToken(line);
				if (group == "off") smoothing = 0;
				else if (group == "on") smoothing = 1;
				else if (!group.empty()) {
					uint32_t number;
					const auto parsed = std::from_chars(group.data(), group.data() + group.size(), number);
					if (parsed.ec == std::errc() && parsed.ptr == group.data() + group.size()) smoothing = number;
				}
			}
			else if (keyword == "f") {
				if (groups && (groups->Runs.empty() || groups->Runs.back().first != material))
					groups->Runs.emplace_back(material, static_cast<uint32_t>(outMesh.Indices.size()));
				polygon.clear();
				for (std::string_view token = NextToken(line); !token.empty(); token = NextToken(line)) {
					const size_t slash = token.find('/');
					std::string_view uvToken;
					std::string_view normalToken;
					if (slash != std::string_view::npos) {
						const std::string_view rest = token.substr(slash + 1);
						const size_t secondSlash = rest.find('/');
						uvToken = rest.substr(0, secondSlash);
						if (secondSlash != std::string_view::npos) normalToken = rest.substr(secondSlash + 1);
					}
					Corner corner{ ResolveIndex(token.substr(0, slash), positions.size()),
						ResolveIndex(uvToken, uvs.size()), ResolveIndex(normalToken, normals.size()) };
					if (corner.Position < 0 || corner.Uv == k_BadIndex || corner.Normal == k_BadIndex) {
						return fail("face index '" + std::string(token) + "' is out of range");
					}

					if (corner.Normal < 0) corner.Smoothing = smoothing ? smoothing : (1ull << 32) + lineNumber;
					const auto [vertex, inserted] = vertexByCorner.TryAdd(corner);
					if (inserted) {
						if (outMesh.Vertices.size() >= std::numeric_limits<uint32_t>::max()) return fail("too many vertices");
						const glm::vec3& p = positions[static_cast<size_t>(corner.Position)];
						const glm::vec3 n = corner.Normal >= 0 ? normals[static_cast<size_t>(corner.Normal)] : glm::vec3(0.0f);
						const glm::vec2 uv = corner.Uv >= 0 ? uvs[static_cast<size_t>(corner.Uv)] : glm::vec2(0.0f);
						outMesh.Vertices.push_back(MeshVertex{ { p.x, p.y, p.z }, { n.x, n.y, n.z }, { uv.x, 1.0f - uv.y } });
						if (corner.Normal < 0) {
							corner.Uv = k_NoIndex;
							vertexGroups.push_back(normalGroups.TryAdd(corner).first);
						} else vertexGroups.push_back(UINT32_MAX);
					}
					polygon.push_back(vertex);
				}
				if (polygon.size() < 3) return fail("a face needs at least three vertices");
				if (polygon.size() == 3) {
					outMesh.Indices.insert(outMesh.Indices.end(), polygon.begin(), polygon.end());
					continue;
				}
				// Reuse the FBX triangulator for concave faces, keeping OBJ corner attributes intact.
				if (polygon.size() > UINT32_MAX / 3) return fail("too many corners in face");
				points.resize(polygon.size());
				local.resize(polygon.size());
				for (uint32_t i = 0; i < polygon.size(); ++i) {
					const auto& p = outMesh.Vertices[polygon[i]].Position;
					points[i] = { p[0], p[1], p[2] };
					local[i] = i;
				}
				ufbx_mesh face{};
				face.num_indices = polygon.size();
				face.vertex_position.exists = true;
				face.vertex_position.values = { points.data(), points.size() };
				face.vertex_position.indices = { local.data(), local.size() };
				triangles.resize((polygon.size() - 2) * 3);
				const auto count = ufbx_triangulate_face(triangles.data(), triangles.size(), &face, { 0, uint32_t(polygon.size()) });
				if (!count) return fail("could not triangulate face");
				// Preserve the original index order for quads split along the first diagonal.
				if (polygon.size() == 4 && triangles[5] == 0) std::rotate(triangles.begin() + 3, triangles.begin() + 5, triangles.end());
				for (size_t i = 0; i < count * 3; ++i) outMesh.Indices.push_back(polygon[triangles[i]]);
			}
			// o, g, l, p, ... don't change the triangle geometry.
		}

		if (outMesh.Indices.empty()) {
			if (outError) *outError = "the file contains no faces";
			outMesh = {};
			return false;
		}

		if (normalGroups.Size() > 0) {
			std::vector<glm::vec3> accumulated(normalGroups.Size(), glm::vec3(0.0f));
			for (size_t i = 0; i + 2 < outMesh.Indices.size(); i += 3) {
				const uint32_t corners[3] = { outMesh.Indices[i], outMesh.Indices[i + 1], outMesh.Indices[i + 2] };
				glm::vec3 p[3];
				for (int k = 0; k < 3; ++k) {
					const auto& pos = outMesh.Vertices[corners[k]].Position;
					p[k] = { pos[0], pos[1], pos[2] };
				}
				// Unnormalized cross product: larger faces weigh more.
				const glm::vec3 faceNormal = glm::cross(p[1] - p[0], p[2] - p[0]);
				for (uint32_t corner : corners) if (vertexGroups[corner] != UINT32_MAX) accumulated[vertexGroups[corner]] += faceNormal;
			}
			for (size_t v = 0; v < outMesh.Vertices.size(); ++v) {
				if (vertexGroups[v] == UINT32_MAX) continue;
				const glm::vec3 sum = accumulated[vertexGroups[v]];
				const float length = glm::length(sum);
				const glm::vec3 n = length > 1e-12f ? sum / length : glm::vec3(0.0f, 1.0f, 0.0f);
				MeshVertex& vertex = outMesh.Vertices[v];
				vertex.Normal[0] = n.x;
				vertex.Normal[1] = n.y;
				vertex.Normal[2] = n.z;
			}
		}
		return true;
	}

	bool ParseObjMesh(std::string_view text, PrimitiveMeshData& outMesh, std::string* outError) {
		return ParseObjGeometry(text, outMesh, outError, nullptr);
	}

	void RecalculateNormals(PrimitiveMeshData& mesh) {
		std::vector<glm::vec3> accumulated(mesh.Vertices.size(), glm::vec3(0.0f));
		for (size_t i = 0; i + 2 < mesh.Indices.size(); i += 3) {
			const uint32_t corners[3] = { mesh.Indices[i], mesh.Indices[i + 1], mesh.Indices[i + 2] };
			if (corners[0] >= mesh.Vertices.size() || corners[1] >= mesh.Vertices.size() || corners[2] >= mesh.Vertices.size()) continue;
			glm::vec3 p[3];
			for (int k = 0; k < 3; ++k) {
				const MeshVertex& v = mesh.Vertices[corners[k]];
				p[k] = glm::vec3(v.Position[0], v.Position[1], v.Position[2]);
			}
			// Unnormalized cross product: larger faces weigh more.
			const glm::vec3 faceNormal = glm::cross(p[1] - p[0], p[2] - p[0]);
			for (uint32_t corner : corners) accumulated[corner] += faceNormal;
		}
		for (size_t v = 0; v < mesh.Vertices.size(); ++v) {
			const float length = glm::length(accumulated[v]);
			const glm::vec3 n = length > 1e-12f ? accumulated[v] / length : glm::vec3(0.0f, 1.0f, 0.0f);
			mesh.Vertices[v].Normal[0] = n.x;
			mesh.Vertices[v].Normal[1] = n.y;
			mesh.Vertices[v].Normal[2] = n.z;
		}
	}

	const MeshAsset* MeshLibrary::Get(uint64_t guid) {
		if (guid == 0) return nullptr;
		auto& entries = Entries();
		auto it = entries.find(guid);
		if (it != entries.end() && it->second.Runtime) {
			return it->second.Valid ? &it->second.Value : nullptr;
		}
		if (IsRuntimeMeshGuid(guid)) return nullptr;
		if (it == entries.end()) {
			it = entries.emplace(guid, Entry{}).first;
			LoadEntry(guid, it->second);
		}
		else if ((!it->second.Valid || it->second.ReloadPending)
			&& std::chrono::steady_clock::now() - it->second.LastAttempt > std::chrono::seconds(1)) {
			LoadEntry(guid, it->second);
		}
		it->second.LastUsed = std::chrono::steady_clock::now();
		it->second.UsedSincePurge = true;
		return it->second.Valid ? &it->second.Value : nullptr;
	}

	void MeshLibrary::Preload(std::span<const uint64_t> guids) {
		struct Load {
			uint64_t Guid = 0;
			std::string Path;
			MeshAsset Asset;
			bool Loaded = false;
		};
		std::vector<Load> loads;
		std::unordered_set<uint64_t> seen;
		for (const uint64_t guid : guids) {
			if (guid == 0 || IsRuntimeMeshGuid(guid) || Entries().contains(guid) || !seen.insert(guid).second) continue;
			if (std::string path = AssetRegistry::ResolvePath(guid); !path.empty()) loads.push_back({ guid, std::move(path) });
		}
		if (loads.size() < 2) return;
		ParallelFor(size_t(0), loads.size(), [&loads](size_t index) {
			Load& load = loads[index];
			try { load.Loaded = LoadAssetFromFile(load.Path, load.Asset); }
			catch (...) {} // Get repeats the load and reports it where the mesh is used.
		}, 1);
		for (Load& load : loads) if (load.Loaded) StoreLoadedAsset(load.Guid, load.Path, std::move(load.Asset));
	}

    const MeshAsset* MeshLibrary::PeekLoaded(uint64_t guid) {
        const auto it = Entries().find(guid);
        return it != Entries().end() && it->second.Valid ? &it->second.Value : nullptr;
    }

	const MeshAsset* MeshLibrary::FindLoaded(uint64_t guid) {
		const auto it = Entries().find(guid);
		if (it == Entries().end() || !it->second.Valid) return nullptr;
		it->second.LastUsed = std::chrono::steady_clock::now();
		it->second.UsedSincePurge = true;
		return &it->second.Value;
	}

	const MeshAsset* MeshLibrary::StoreLoadedAsset(uint64_t guid, const std::string& path, MeshAsset&& asset) {
		if (guid == 0 || IsRuntimeMeshGuid(guid) || path.empty()) return nullptr;
		if (const MeshAsset* existing = FindLoaded(guid)) return existing;
		if (asset.Data.Vertices.empty() || asset.Data.Indices.empty()) return nullptr;
		for (uint32_t index : asset.Data.Indices) {
			if (index >= asset.Data.Vertices.size()) return nullptr;
		}

		Entry& entry = Entries()[guid];
		entry = Entry{};
		entry.Path = path;
		entry.Dependencies = std::move(asset.SourceDependencies);
		if (entry.Dependencies.empty()) entry.Dependencies[path] = FileStamp::Read(path);
		entry.Value = std::move(asset);
		UpdateBounds(entry.Value);
		entry.Value.Revision = NextRevision();
		entry.Valid = true;
		entry.LastAttempt = entry.LastUsed = std::chrono::steady_clock::now();
		entry.UsedSincePurge = true;
		return &entry.Value;
	}

	bool IsMeshFileExtension(std::string_view extension) {
		return extension == k_ObjMeshExtension || extension == k_FbxMeshExtension || extension == k_GltfMeshExtension || extension == k_GlbMeshExtension;
	}

	bool MeshLibrary::LoadFromFile(const std::string& path, PrimitiveMeshData& outMesh) {
		MeshAsset asset;
		if (!LoadAssetFromFile(path, asset)) return false;
		outMesh = std::move(asset.Data);
		return true;
	}

	bool MeshLibrary::LoadAssetFromFile(const std::string& path, MeshAsset& outAsset) {
		std::unordered_map<std::string, FileStamp> dependencies;
		const bool loaded = LoadMeshAsset(path, outAsset, &dependencies);
		outAsset.SourceDependencies = std::move(dependencies);
		return loaded;
	}

	namespace {
		bool ReadObjMaterials(const std::filesystem::path& model, const ObjGroups& groups, MeshAsset& asset,
			std::unordered_map<std::string, FileStamp>* dependencies, std::string& error) {
			if (groups.Libraries.empty() && (groups.Runs.empty() || (groups.Runs.size() == 1 && groups.Runs.front().first.empty()))) return true;
			std::unordered_map<std::string, uint32_t> slots;
			std::unordered_map<std::string, int32_t> images;
			std::error_code ec;
			const auto root = std::filesystem::weakly_canonical(std::filesystem::absolute(model).parent_path(), ec);
			if (ec) { error = "cannot resolve model directory"; return false; }
			auto resolve = [&](const std::filesystem::path& directory, const std::string& name, std::string& result) {
				auto normalized = name;
				std::replace(normalized.begin(), normalized.end(), '\\', '/');
				const auto local = Path::FromUtf8(normalized);
				if (name.empty() || name.find(':') != std::string::npos || name.find('\0') != std::string::npos || local.has_root_path()) {
					error = "invalid model dependency '" + name + "'"; return false;
				}
				const auto file = std::filesystem::weakly_canonical(directory / local, ec);
				const auto relative = file.lexically_relative(root);
				if (ec || relative.empty() || *relative.begin() == "..") {
					error = "model dependency escapes import directory: " + name; return false;
				}
				result = Path::ToUtf8(file);
				// Track absent sidecars too, so copying them in later refreshes the fallback.
				if (dependencies) (*dependencies)[result] = FileStamp::Read(result);
				return true;
			};
			auto addMaterial = [&](const std::string& name) -> ImportedMeshMaterial& {
				slots.emplace(name, static_cast<uint32_t>(asset.Materials.size()));
				auto& added = asset.Materials.emplace_back();
				added.Name = name;
				added.Key = name.empty() ? "default" : "name:" + name;
				return added;
			};
			bool missingLibrary = false;
			for (const auto& library : groups.Libraries) {
				std::string path;
				if (!resolve(root, library, path)) return false;
				if (!File::Exists(path)) {
					FNK_CORE_WARN_TAG("Mesh", "Missing OBJ material library '{}' for '{}', using defaults for undefined materials", path, Path::ToUtf8(model));
					missingLibrary = true;
					continue;
				}
				const std::string source = File::ReadAllText(path);
				std::istringstream lines(source);
				ImportedMeshMaterial* current = nullptr;
				for (std::string raw; std::getline(lines, raw);) {
					std::string_view line(raw);
					line = line.substr(0, line.find('#'));
					const auto key = NextToken(line);
					if (key.empty()) continue;
					const std::string argument = ObjArgument(line);
					error = "invalid " + std::string(key) + " in '" + path + "'";
					if (key == "newmtl") {
						if (argument.empty() || slots.contains(argument)) return false;
						current = &addMaterial(argument);
						continue;
					}
					if (!current) return false;
					auto& surface = current->Surface;
					auto scalar = [&](float& value) {
						return ParseFloat(NextToken(line), value) && std::isfinite(value);
					};
					if (key == "Kd" || key == "Ke") {
						Color& color = key == "Kd" ? surface.BaseColor : surface.EmissiveColor;
						if (!scalar(color.r) || !scalar(color.g) || !scalar(color.b)) return false;
					} else if (key == "d" || key == "Tr" || key == "Ns" || key == "Pr" || key == "Pm") {
						float value;
						if (!scalar(value)) return false;
						if (key == "Ns") surface.Roughness = std::sqrt(2.0f / (std::max(0.0f, value) + 2.0f));
						else if (key == "Pr") surface.Roughness = std::clamp(value, 0.f, 1.f);
						else if (key == "Pm") surface.Metallic = std::clamp(value, 0.f, 1.f);
						else {
							surface.BaseColor.a = std::clamp(key == "Tr" ? 1.0f - value : value, 0.0f, 1.0f);
							surface.Surface = surface.BaseColor.a < 1.0f ? MaterialSurface::Transparent : MaterialSurface::Opaque;
						}
					} else if ((key == "map_Kd" || key == "norm" || key == "map_Kn" || key == "map_Ke" || key == "map_AO")
						&& !argument.starts_with('-')) {
						const int slot = key == "map_Kd" ? 0 : key == "map_Ke" ? 3 : key == "map_AO" ? 4 : 1;
						std::string texture;
						if (!resolve(Path::FromUtf8(path).parent_path(), argument, texture)) return false;
						if (!File::Exists(texture)) {
							FNK_CORE_WARN_TAG("Mesh", "Missing OBJ texture '{}' for material '{}' in '{}', using material values", texture, current->Name, path);
							current->Textures[slot] = -1;
							continue;
						}
						auto [it, inserted] = images.try_emplace(texture, static_cast<int32_t>(asset.Textures.size()));
						if (inserted) {
							auto image = ImageProcessing::Decode(File::ReadAllBytes(texture));
							if (!image) { error = "cannot decode '" + texture + "'"; return false; }
							asset.Textures.emplace_back().Image = std::move(image);
						}
						current->Textures[slot] = it->second;
					} else {
						FNK_CORE_WARN_TAG("Mesh", "Unsupported MTL directive or options '{}' in '{}'", raw, path);
					}
				}
			}
			for (size_t i = 0; i < groups.Runs.size(); ++i) {
				const auto& [name, first] = groups.Runs[i];
				if (!slots.contains(name)) {
					if (!missingLibrary && !name.empty()) FNK_CORE_WARN_TAG("Mesh", "Undefined OBJ material '{}' in '{}'", name, Path::ToUtf8(model));
					addMaterial(name);
				}
				const auto end = i + 1 < groups.Runs.size() ? groups.Runs[i + 1].second : static_cast<uint32_t>(asset.Data.Indices.size());
				asset.Submeshes.push_back({ first, end - first, slots.at(name) });
			}
			error.clear();
			return true;
		}

		bool LoadMeshAsset(const std::string& path, MeshAsset& outAsset, std::unordered_map<std::string, FileStamp>* dependencies) {
			outAsset = MeshAsset{};
			if (dependencies) (*dependencies)[path] = FileStamp::Read(path);
			if (!File::Exists(path)) return false;
			// Recorded even when parsing fails, so fixing the file on disk triggers a reload.
			KnownFileStamps::Record(path);
			std::string error;
			const std::filesystem::path nativePath = Path::FromUtf8(path);
			std::string extension = Path::ToUtf8(nativePath.extension());
			std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			bool loaded = false;
			if (extension == k_GltfMeshExtension || extension == k_GlbMeshExtension || extension == k_FbxMeshExtension) {
				const std::vector<uint8_t> bytes = File::ReadAllBytes(path);
				const std::filesystem::path directory = nativePath.parent_path();
				auto readExternal = [&](const std::string& uri, std::vector<uint8_t>& out) {
					std::string external;
					if (!ResolveExternalBufferPath(directory, uri, external)) return false;
					if (dependencies) (*dependencies)[external] = FileStamp::Read(external);
					if (!File::Exists(external)) return false;
					out = File::ReadAllBytes(external);
					KnownFileStamps::Record(external);
					return true;
				};
				loaded = extension == k_FbxMeshExtension ? ParseFbx(bytes, readExternal, outAsset, &error)
					: ParseGltf(bytes, readExternal, outAsset, &error);
			}
			else {
				ObjGroups groups;
				loaded = ParseObjGeometry(File::ReadAllText(path), outAsset.Data, &error, &groups)
					&& ReadObjMaterials(nativePath, groups, outAsset, dependencies, error);
			}
			if (!loaded) {
				FNK_CORE_WARN_TAG("Mesh", "Could not load mesh '{}': {}", path, error);
				return false;
			}
			return true;
		}
	}

	void MeshLibrary::Invalidate(uint64_t guid) {
		if (IsRuntimeMeshGuid(guid)) return;
		Entries().erase(guid);
	}

	size_t MeshLibrary::ReloadChangedFromDisk() {
		size_t reloaded = 0;
		for (auto& [guid, entry] : Entries()) {
			if (entry.Path.empty() || !std::any_of(entry.Dependencies.begin(), entry.Dependencies.end(), [](const auto& dependency) {
				return FileStamp::Read(dependency.first) != dependency.second;
			})) continue;
			if (LoadEntry(guid, entry)) ++reloaded;
		}
		return reloaded;
	}

	size_t MeshLibrary::PurgeUnused(std::chrono::milliseconds maxIdle) {
		const auto now = std::chrono::steady_clock::now();
		auto& entries = Entries();
		const size_t before = entries.size();
		for (auto it = entries.begin(); it != entries.end();) {
			Entry& entry = it->second;
			const bool used = std::exchange(entry.UsedSincePurge, false);
			if (!entry.Runtime && !used && now - entry.LastUsed >= maxIdle) {
				it = entries.erase(it);
			}
			else {
				++it;
			}
		}
		return before - entries.size();
	}


	size_t MeshLibrary::GetLoadedCount() {
		size_t count = 0;
		for (const auto& [guid, entry] : Entries()) if (entry.Valid) ++count;
		return count;
	}
	void MeshLibrary::Clear() {
		AssetLoader::Invalidate(AssetKind::Mesh);
		std::erase_if(Entries(), [](const auto& pair) { return !pair.second.Runtime; });
	}

	uint64_t MeshLibrary::CreateRuntime() {
		static uint64_t s_NextRuntimeId = 0;
		const uint64_t guid = k_RuntimeMeshGuidBase | (++s_NextRuntimeId & 0x0000FFFFFFFFFFFFULL);
		Entry& entry = Entries()[guid];
		entry = Entry{};
		entry.Runtime = true;
		entry.Value.Revision = NextRevision();
		return guid;
	}

	bool MeshLibrary::SetRuntimeData(uint64_t guid, PrimitiveMeshData&& data) {
		auto it = Entries().find(guid);
		if (it == Entries().end() || !it->second.Runtime) return false;
		const size_t vertexCount = data.Vertices.size();
		for (uint32_t index : data.Indices) {
			if (index >= vertexCount) return false;
		}
		Entry& entry = it->second;
		entry.Value.Data = std::move(data);
		entry.Value.Data.Indices.resize(entry.Value.Data.Indices.size() / 3 * 3);
		UpdateBounds(entry.Value);
		entry.Value.Revision = NextRevision();
		entry.Valid = !entry.Value.Data.Indices.empty();
		return true;
	}

	bool MeshLibrary::WriteRuntimeData(uint64_t guid, const float* positions, const float* normals, const float* uvs, size_t vertexCount,
		const uint32_t* indices, size_t indexCount) {
		auto it = Entries().find(guid);
		if (it == Entries().end() || !it->second.Runtime) return false;
		if ((vertexCount > 0 && !positions) || (indexCount > 0 && !indices)) return false;
		uint32_t maxIndex = 0;
		for (size_t i = 0; i < indexCount; ++i) maxIndex = std::max(maxIndex, indices[i]);
		if (indexCount > 0 && maxIndex >= vertexCount) return false;

		Entry& entry = it->second;
		PrimitiveMeshData& data = entry.Value.Data;
		// resize/assign keep the capacity, so a mesh rewritten every frame or every world rebuild stops allocating.
		data.Vertices.resize(vertexCount);
		glm::vec3 minPoint(std::numeric_limits<float>::max());
		glm::vec3 maxPoint(std::numeric_limits<float>::lowest());
		MeshVertex* out = data.Vertices.data();
		for (size_t i = 0; i < vertexCount; ++i) {
			MeshVertex& v = out[i];
			const float* p = positions + i * 3;
			v.Position[0] = p[0]; v.Position[1] = p[1]; v.Position[2] = p[2];
			minPoint = glm::min(minPoint, glm::vec3(p[0], p[1], p[2]));
			maxPoint = glm::max(maxPoint, glm::vec3(p[0], p[1], p[2]));
			if (normals) { v.Normal[0] = normals[i * 3]; v.Normal[1] = normals[i * 3 + 1]; v.Normal[2] = normals[i * 3 + 2]; }
			else { v.Normal[0] = v.Normal[1] = v.Normal[2] = 0.0f; }
			if (uvs) { v.UV[0] = uvs[i * 2]; v.UV[1] = uvs[i * 2 + 1]; }
			else { v.UV[0] = v.UV[1] = 0.0f; }
			v.Tangent[0] = v.Tangent[1] = v.Tangent[2] = v.Tangent[3] = 0.0f;
		}
		data.Indices.assign(indices, indices + indexCount / 3 * 3);
		if (!normals) RecalculateNormals(data);
		entry.Value.BoundsMin = vertexCount ? minPoint : glm::vec3(0.0f);
		entry.Value.BoundsMax = vertexCount ? maxPoint : glm::vec3(0.0f);
		entry.Value.Revision = NextRevision();
		entry.Valid = !data.Indices.empty();
		return true;
	}

	bool MeshLibrary::DestroyRuntime(uint64_t guid) {
		auto it = Entries().find(guid);
		if (it == Entries().end() || !it->second.Runtime) return false;
		Entries().erase(it);
		return true;
	}

	void MeshLibrary::DestroyAllRuntime() {
		for (auto it = Entries().begin(); it != Entries().end();) {
			it = it->second.Runtime ? Entries().erase(it) : std::next(it);
		}
	}

	bool MeshLibrary::IsLiveRuntime(uint64_t guid) {
		auto it = Entries().find(guid);
		return it != Entries().end() && it->second.Runtime;
	}

	size_t MeshLibrary::RuntimeCount() {
		return static_cast<size_t>(std::count_if(Entries().begin(), Entries().end(), [](const auto& pair) { return pair.second.Runtime; }));
	}

}
