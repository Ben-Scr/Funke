#include "pch.hpp"
#include "Graphics/GltfImporter.hpp"

#include "Graphics/MeshAsset.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Serialization/Json.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include <filesystem>

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <limits>
#include <memory>
#include <unordered_map>

namespace Funke {
	namespace {
		using Json::Value;

		constexpr uint32_t k_GlbMagic = 0x46546C67;
		constexpr uint32_t k_GlbJsonChunk = 0x4E4F534A;
		constexpr uint32_t k_GlbBinChunk = 0x004E4942;
		constexpr size_t k_MaxAccessorElements = size_t(4) * 1024 * 1024;
		constexpr size_t k_MaxAccessorDecodedBytes = size_t(64) * 1024 * 1024;
		constexpr size_t k_MaxUnbackedAccessorDecodedBytes = size_t(8) * 1024 * 1024;
		constexpr size_t k_MaxAssetDecodedAccessorBytes = size_t(256) * 1024 * 1024;
		constexpr size_t k_MaxAssetVertices = size_t(4) * 1024 * 1024;
		constexpr size_t k_MaxAssetIndices = size_t(12) * 1024 * 1024;
		constexpr size_t k_MaxAssetNodes = 65'536;
		constexpr size_t k_MaxAssetJoints = 65'535;
		// Morph data is decoded target by target and freed again, so it has its own total.
		constexpr size_t k_MaxAssetDecodedMorphBytes = size_t(2) * 1024 * 1024 * 1024;
		constexpr size_t k_MaxAssetAnimationSamples = size_t(4) * 1024 * 1024;

		const Value* Member(const Value& v, std::string_view key) {
			return v.IsObject() ? v.FindMember(key) : nullptr;
		}

		const Value::Array& ArrayMember(const Value& v, std::string_view key) {
			static const Value::Array s_Empty;
			const Value* m = Member(v, key);
			return m && m->IsArray() ? m->GetArray() : s_Empty;
		}

		int64_t IntMember(const Value& v, std::string_view key, int64_t fallback) {
			const Value* m = Member(v, key);
			return m && m->IsNumber() ? m->AsInt64Or(fallback) : fallback;
		}

		std::string StringMember(const Value& v, std::string_view key) {
			const Value* m = Member(v, key);
			return m && m->IsString() ? m->AsStringOr() : std::string{};
		}

		bool ReadFloats(const Value& v, std::string_view key, float* out, size_t count) {
			const Value::Array& values = ArrayMember(v, key);
			if (values.size() != count) return false;
			for (size_t i = 0; i < count; ++i) out[i] = static_cast<float>(values[i].AsDoubleOr(out[i]));
			return true;
		}

		uint32_t ReadU32(const uint8_t* p) {
			uint32_t value = 0;
			std::memcpy(&value, p, sizeof(value));
			return value;
		}

		std::string PercentDecode(std::string_view uri) {
			auto hex = [](char c) -> int {
				if (c >= '0' && c <= '9') return c - '0';
				if (c >= 'a' && c <= 'f') return c - 'a' + 10;
				if (c >= 'A' && c <= 'F') return c - 'A' + 10;
				return -1;
			};
			std::string out;
			out.reserve(uri.size());
			for (size_t i = 0; i < uri.size(); ++i) {
				if (uri[i] == '%' && i + 2 < uri.size() && hex(uri[i + 1]) >= 0 && hex(uri[i + 2]) >= 0) {
					out.push_back(static_cast<char>(hex(uri[i + 1]) * 16 + hex(uri[i + 2])));
					i += 2;
				}
				else {
					out.push_back(uri[i]);
				}
			}
			return out;
		}

		bool HasUriScheme(std::string_view uri) {
			if (uri.empty() || std::isalpha(static_cast<unsigned char>(uri.front())) == 0) return false;
			for (size_t i = 1; i < uri.size(); ++i) {
				const unsigned char c = static_cast<unsigned char>(uri[i]);
				if (c == ':') return true;
				if (std::isalnum(c) == 0 && c != '+' && c != '-' && c != '.') return false;
			}
			return false;
		}

		bool DecodeExternalUri(std::string_view uri, std::string& out) {
			out = PercentDecode(uri);
			if (out.empty() || out.find('\0') != std::string::npos || HasUriScheme(out)
				|| out.front() == '/' || out.front() == '\\') return false;
			size_t begin = 0;
			while (begin <= out.size()) {
				const size_t end = out.find_first_of("/\\", begin);
				if (out.substr(begin, end - begin) == "..") return false;
				if (end == std::string::npos) break;
				begin = end + 1;
			}
			return true;
		}

		class Importer {
		public:
			Importer(const GltfExternalReader& readExternal, std::string& error) : m_ReadExternal(readExternal), m_Error(error) {}

			bool ReadDocument(std::span<const uint8_t> bytes, std::span<const uint8_t>& binChunk) {
				std::string_view jsonText;
				if (bytes.size() >= 12 && ReadU32(bytes.data()) == k_GlbMagic) {
					if (!SplitGlb(bytes, jsonText, binChunk)) return false;
				}
				else {
					jsonText = std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
				}
				std::string parseError;
				if (!Json::TryParse(jsonText, m_Root, &parseError) || !m_Root.IsObject()) {
					return Fail("invalid JSON: " + parseError);
				}
				if (const Value* asset = Member(m_Root, "asset"); !asset || !StringMember(*asset, "version").starts_with("2")) {
					return Fail("only glTF 2.0 is supported");
				}
				return true;
			}

			bool BuildPrefab(std::span<const uint8_t> bytes, const std::string& destination, const GltfBeforeWrite& beforeWrite);

			bool Run(std::span<const uint8_t> bytes, MeshAsset& out) {
				std::span<const uint8_t> binChunk;
				if (!ReadDocument(bytes, binChunk)) return false;
				for (const auto& extension : ArrayMember(m_Root, "extensionsRequired")) {
					if (extension.AsStringOr() != "KHR_materials_unlit")
						return Fail("required glTF extension is not supported: " + extension.AsStringOr());
				}
				if (!LoadBuffers(binChunk) || !LoadMaterials() || !LoadNodes() || !LoadSkins() || !LoadMeshes() || !LoadAnimations()) return false;
				if (m_Indices.empty()) return Fail("the file contains no triangle meshes");
				return Finish(out);
			}

		private:
			bool Fail(std::string message) {
				m_Error = std::move(message);
				return false;
			}

			bool AllocateAccessorOutput(int64_t index, size_t valueCount, bool unbacked, std::vector<double>& out) {
				if (valueCount > out.max_size() || valueCount > k_MaxAccessorDecodedBytes / sizeof(double)) {
					return Fail("accessor " + std::to_string(index) + " exceeds the decoded byte limit");
				}
				const size_t decodedBytes = valueCount * sizeof(double);
				if (unbacked && decodedBytes > k_MaxUnbackedAccessorDecodedBytes) {
					return Fail("accessor " + std::to_string(index) + " exceeds the unbacked decoded byte limit");
				}
				if (m_DecodedAccessorBytes > k_MaxAssetDecodedAccessorBytes - decodedBytes) {
					return Fail("glTF accessors exceed the decoded byte budget");
				}
				m_DecodedAccessorBytes += decodedBytes;
				out.assign(valueCount, 0.0);
				return true;
			}

			bool SplitGlb(std::span<const uint8_t> bytes, std::string_view& outJson, std::span<const uint8_t>& outBin) {
				if (ReadU32(bytes.data() + 4) != 2) return Fail("only glTF 2.0 .glb files are supported");
				const size_t length = std::min<size_t>(ReadU32(bytes.data() + 8), bytes.size());
				size_t offset = 12;
				while (offset + 8 <= length) {
					const uint32_t chunkLength = ReadU32(bytes.data() + offset);
					const uint32_t chunkType = ReadU32(bytes.data() + offset + 4);
					offset += 8;
					if (chunkLength > length - offset) return Fail("truncated .glb chunk");
					if (chunkType == k_GlbJsonChunk && outJson.empty()) {
						outJson = std::string_view(reinterpret_cast<const char*>(bytes.data() + offset), chunkLength);
					}
					else if (chunkType == k_GlbBinChunk && outBin.empty()) {
						outBin = bytes.subspan(offset, chunkLength);
					}
					offset += (chunkLength + 3u) & ~size_t(3);
				}
				return outJson.empty() ? Fail(".glb has no JSON chunk") : true;
			}

			bool LoadBuffers(std::span<const uint8_t> binChunk) {
				const Value::Array& buffers = ArrayMember(m_Root, "buffers");
				m_Buffers.resize(buffers.size());
				for (size_t i = 0; i < buffers.size(); ++i) {
					const int64_t byteLength = IntMember(buffers[i], "byteLength", 0);
					const std::string uri = StringMember(buffers[i], "uri");
					std::vector<uint8_t>& data = m_Buffers[i];
					if (uri.empty()) {
						if (i != 0 || binChunk.empty()) return Fail("buffer " + std::to_string(i) + " has no data");
						data.assign(binChunk.begin(), binChunk.end());
					}
					else if (uri.starts_with("data:")) {
						const size_t comma = uri.find(',');
						if (comma == std::string::npos || uri.substr(0, comma).find(";base64") == std::string::npos
							|| !DecodeBase64(std::string_view(uri).substr(comma + 1), data)) {
							return Fail("buffer " + std::to_string(i) + " has an unsupported data uri");
						}
					}
					else {
						std::string externalUri;
						if (!DecodeExternalUri(uri, externalUri)) {
							return Fail("buffer " + std::to_string(i) + " has an unsafe external uri");
						}
						if (!m_ReadExternal || !m_ReadExternal(externalUri, data)) {
							return Fail("could not read buffer '" + uri + "'");
						}
					}
					if (byteLength < 0 || data.size() < static_cast<size_t>(byteLength)) {
						return Fail("buffer " + std::to_string(i) + " is shorter than its byteLength");
					}
				}
				return true;
			}

			// Decodes count elements from rawOffset inside a bufferView; a null out only checks the range.
			bool ReadElements(int64_t viewId, int64_t rawOffset, size_t count, int components, int64_t componentType, bool normalized, double* out) {
				size_t componentSize = 0;
				switch (componentType) {
				case 5120: case 5121: componentSize = 1; break;
				case 5122: case 5123: componentSize = 2; break;
				case 5125: case 5126: componentSize = 4; break;
				default: return Fail("an accessor has an unsupported componentType");
				}
				const Value::Array& views = ArrayMember(m_Root, "bufferViews");
				if (viewId < 0 || static_cast<size_t>(viewId) >= views.size()) return Fail("bufferView " + std::to_string(viewId) + " does not exist");
				const Value& view = views[static_cast<size_t>(viewId)];
				const int64_t bufferId = IntMember(view, "buffer", -1);
				if (bufferId < 0 || static_cast<size_t>(bufferId) >= m_Buffers.size()) return Fail("bufferView " + std::to_string(viewId) + " has no buffer");
				const std::vector<uint8_t>& buffer = m_Buffers[static_cast<size_t>(bufferId)];

				const size_t elementSize = componentSize * static_cast<size_t>(components);
				const int64_t rawViewOffset = IntMember(view, "byteOffset", 0);
				const int64_t rawViewLength = IntMember(view, "byteLength", 0);
				const int64_t rawStride = IntMember(view, "byteStride", 0);
				if (rawViewOffset < 0 || rawViewLength < 0 || rawOffset < 0 || rawStride < 0
					|| static_cast<uint64_t>(rawViewOffset) > buffer.size()
					|| static_cast<uint64_t>(rawViewLength) > buffer.size() - static_cast<size_t>(rawViewOffset))
					return Fail("invalid bufferView range");
				if (rawStride != 0 && (rawStride < 4 || rawStride > 252 || rawStride % 4 != 0 || static_cast<size_t>(rawStride) < elementSize))
					return Fail("invalid accessor stride");
				const size_t viewOffset = static_cast<size_t>(rawViewOffset);
				const size_t viewLength = static_cast<size_t>(rawViewLength);
				const size_t stride = rawStride == 0 ? elementSize : static_cast<size_t>(rawStride);
				if (static_cast<uint64_t>(rawOffset) > viewLength) return Fail("accessor offset exceeds its bufferView");
				const size_t offset = static_cast<size_t>(rawOffset);
				if (count > 0 && (elementSize > viewLength - offset || count - 1 > (viewLength - offset - elementSize) / stride))
					return Fail("accessor exceeds its bufferView");
				if (!out) return true;

				const uint8_t* base = buffer.data() + viewOffset + offset;
				for (size_t e = 0; e < count; ++e) {
					const uint8_t* element = base + e * stride;
					for (int c = 0; c < components; ++c) {
						const uint8_t* p = element + static_cast<size_t>(c) * componentSize;
						double value = 0.0;
						switch (componentType) {
						case 5120: { int8_t x; std::memcpy(&x, p, 1); value = normalized ? std::max(x / 127.0, -1.0) : x; break; }
						case 5121: { uint8_t x; std::memcpy(&x, p, 1); value = normalized ? x / 255.0 : x; break; }
						case 5122: { int16_t x; std::memcpy(&x, p, 2); value = normalized ? std::max(x / 32767.0, -1.0) : x; break; }
						case 5123: { uint16_t x; std::memcpy(&x, p, 2); value = normalized ? x / 65535.0 : x; break; }
						case 5125: { uint32_t x; std::memcpy(&x, p, 4); value = x; break; }
						case 5126: { float x; std::memcpy(&x, p, 4); value = x; break; }
						default: break;
						}
						out[e * static_cast<size_t>(components) + static_cast<size_t>(c)] = value;
					}
				}
				return true;
			}

			// Accessor values as doubles (exact for every glTF component type); normalized integers map to [0,1] / [-1,1].
			// Sparse accessors replace single elements of their base values (zeros without a bufferView).
			bool ReadAccessor(int64_t index, bool rawIntegers, std::vector<double>& out, int& outComponents) {
				const Value::Array& accessors = ArrayMember(m_Root, "accessors");
				if (index < 0 || static_cast<size_t>(index) >= accessors.size()) return Fail("accessor " + std::to_string(index) + " does not exist");
				const Value& accessor = accessors[static_cast<size_t>(index)];
				const std::string type = StringMember(accessor, "type");
				int components = 0;
				if (type == "SCALAR") components = 1;
				else if (type == "VEC2") components = 2;
				else if (type == "VEC3") components = 3;
				else if (type == "VEC4") components = 4;
				else if (type == "MAT4") components = 16;
				else return Fail("accessor " + std::to_string(index) + " has unsupported type '" + type + "'");

				const int64_t componentType = IntMember(accessor, "componentType", 0);
				if (componentType < 5120 || componentType > 5126 || componentType == 5124) return Fail("accessor " + std::to_string(index) + " has unsupported componentType");
				const int64_t count = IntMember(accessor, "count", 0);
				if (count < 0) return Fail("accessor " + std::to_string(index) + " has an invalid count");
				if (static_cast<uint64_t>(count) > k_MaxAccessorElements) {
					return Fail("accessor " + std::to_string(index) + " exceeds the element limit");
				}
				const size_t valueCount = static_cast<size_t>(count) * static_cast<size_t>(components);
				const bool normalized = !rawIntegers && Member(accessor, "normalized") && Member(accessor, "normalized")->AsBoolOr(false);
				outComponents = components;

				const size_t elements = static_cast<size_t>(count);
				const Value* viewIndex = Member(accessor, "bufferView");
				const int64_t viewId = viewIndex ? viewIndex->AsInt64Or(-1) : -1;
				const int64_t offset = IntMember(accessor, "byteOffset", 0);
				// Range first: a broken count must not allocate.
				if (viewIndex && !ReadElements(viewId, offset, elements, components, componentType, normalized, nullptr)) return false;
				if (!AllocateAccessorOutput(index, valueCount, !viewIndex, out)) return false;
				if (viewIndex && !ReadElements(viewId, offset, elements, components, componentType, normalized, out.data())) return false;

				const Value* sparse = Member(accessor, "sparse");
				if (!sparse) return true;
				const int64_t rawChanged = IntMember(*sparse, "count", 0);
				const Value* indices = Member(*sparse, "indices");
				const Value* values = Member(*sparse, "values");
				if (rawChanged < 0 || static_cast<uint64_t>(rawChanged) > elements || !indices || !values) return Fail("accessor " + std::to_string(index) + " has invalid sparse data");
				const size_t changed = static_cast<size_t>(rawChanged);
				const int64_t indexType = IntMember(*indices, "componentType", 0);
				if (indexType != 5121 && indexType != 5123 && indexType != 5125) return Fail("accessor " + std::to_string(index) + " has an invalid sparse index type");
				std::vector<double> where, what;
				const int64_t indexView = IntMember(*indices, "bufferView", -1), indexOffset = IntMember(*indices, "byteOffset", 0);
				const int64_t valueView = IntMember(*values, "bufferView", -1), valueOffset = IntMember(*values, "byteOffset", 0);
				if (!ReadElements(indexView, indexOffset, changed, 1, indexType, false, nullptr)
					|| !ReadElements(valueView, valueOffset, changed, components, componentType, normalized, nullptr)
					|| !AllocateAccessorOutput(index, changed, false, where)
					|| !AllocateAccessorOutput(index, changed * static_cast<size_t>(components), false, what)
					|| !ReadElements(indexView, indexOffset, changed, 1, indexType, false, where.data())
					|| !ReadElements(valueView, valueOffset, changed, components, componentType, normalized, what.data())) {
					return false;
				}
				for (size_t i = 0; i < changed; ++i) {
					if (where[i] >= static_cast<double>(elements)) return Fail("accessor " + std::to_string(index) + " has a sparse index out of range");
					std::copy_n(what.begin() + static_cast<ptrdiff_t>(i * static_cast<size_t>(components)), components,
						out.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(where[i]) * static_cast<size_t>(components)));
				}
				return true;
			}

			bool LoadMaterials() {
				const auto& textures = ArrayMember(m_Root, "textures");
				const auto& images = ArrayMember(m_Root, "images");
				const auto& samplers = ArrayMember(m_Root, "samplers");
				m_Textures.resize(textures.size());
				std::vector<std::shared_ptr<const ImageData>> decoded(images.size());
				auto texture = [&](const Value& owner, const char* name, int32_t& result) -> bool {
					const auto* info = Member(owner, name);
					if (!info) return true;
					if (IntMember(*info, "texCoord", 0) != 0) return Fail(std::string(name) + ": only TEXCOORD_0 is currently supported");
					if (const auto* extensions = Member(*info, "extensions"); extensions && Member(*extensions, "KHR_texture_transform"))
						return Fail(std::string(name) + ": KHR_texture_transform is not supported");
					const int64_t index = IntMember(*info, "index", -1);
					if (index < 0 || static_cast<size_t>(index) >= textures.size()) return Fail(std::string(name) + ": invalid texture index");
					result = static_cast<int32_t>(index);
					auto& target = m_Textures[static_cast<size_t>(index)];
					if (target.Image) return true;
					const auto& source = textures[static_cast<size_t>(index)];
					const int64_t imageIndex = IntMember(source, "source", -1);
					if (imageIndex < 0 || static_cast<size_t>(imageIndex) >= images.size()) return Fail("texture has no supported image source");
					if (!decoded[static_cast<size_t>(imageIndex)]) {
						const auto& image = images[static_cast<size_t>(imageIndex)];
						const std::string uri = StringMember(image, "uri");
						std::vector<uint8_t> bytes;
						if (uri.starts_with("data:")) {
							const auto comma = uri.find(',');
							if (comma == std::string::npos || uri.substr(0, comma).find(";base64") == std::string::npos
								|| !DecodeBase64(std::string_view(uri).substr(comma + 1), bytes)) return Fail("invalid image data URI");
						}
						else if (!uri.empty()) {
							if (!m_ReadExternal || !m_ReadExternal(PercentDecode(uri), bytes)) return Fail("could not read image '" + uri + "'");
						}
						else {
							const auto& views = ArrayMember(m_Root, "bufferViews");
							const int64_t viewIndex = IntMember(image, "bufferView", -1);
							if (viewIndex < 0 || static_cast<size_t>(viewIndex) >= views.size()) return Fail("image has no valid bufferView");
							const auto& view = views[static_cast<size_t>(viewIndex)];
							const int64_t buffer = IntMember(view, "buffer", -1), offset = IntMember(view, "byteOffset", 0), length = IntMember(view, "byteLength", -1);
							if (buffer < 0 || static_cast<size_t>(buffer) >= m_Buffers.size() || offset < 0 || length <= 0) return Fail("invalid image buffer range");
							const auto& data = m_Buffers[static_cast<size_t>(buffer)];
							if (static_cast<uint64_t>(offset) > data.size() || static_cast<uint64_t>(length) > data.size() - static_cast<size_t>(offset)) return Fail("image exceeds its buffer");
							bytes.assign(data.begin() + offset, data.begin() + offset + length);
						}
						decoded[static_cast<size_t>(imageIndex)] = ImageProcessing::Decode(bytes);
						if (!decoded[static_cast<size_t>(imageIndex)]) return Fail("unsupported or corrupt glTF image");
					}
					target.Image = decoded[static_cast<size_t>(imageIndex)];
					const int64_t sampler = IntMember(source, "sampler", -1);
					if (sampler >= 0) {
						if (static_cast<size_t>(sampler) >= samplers.size()) return Fail("invalid texture sampler");
						const auto& settings = samplers[static_cast<size_t>(sampler)];
						const auto wrap = [](int64_t mode) { return mode == 33071 ? Wrap::Clamp : mode == 33648 ? Wrap::Mirror : Wrap::Repeat; };
						target.WrapU = wrap(IntMember(settings, "wrapS", 10497));
						target.WrapV = wrap(IntMember(settings, "wrapT", 10497));
						const auto min = IntMember(settings, "minFilter", 9987), mag = IntMember(settings, "magFilter", 9729);
						target.Filtering = mag == 9728 && (min == 9728 || min == 9984 || min == 9986) ? Filter::Point
							: min >= 9984 ? Filter::Trilinear : Filter::Bilinear;
					}
					return true;
				};
				const auto scalar = [](const Value& owner, const char* name, float fallback, float maximum = 1.0f) {
					const auto* value = Member(owner, name);
					const float result = value ? static_cast<float>(value->AsDoubleOr(fallback)) : fallback;
					return std::isfinite(result) ? std::clamp(result, 0.0f, maximum) : fallback;
				};
                std::unordered_map<std::string, size_t> nameCounts;
                for (const auto& source : ArrayMember(m_Root, "materials")) ++nameCounts[StringMember(source, "name")];
				for (const auto& source : ArrayMember(m_Root, "materials")) {
					ImportedMeshMaterial imported;
					imported.Name = StringMember(source, "name");
                    imported.Key = !imported.Name.empty() && nameCounts[imported.Name] == 1
                        ? "name:" + imported.Name : "index:" + std::to_string(m_Materials.size());
					auto& material = imported.Surface;
					material.LinearColorFactors = true;
					material.Metallic = material.Roughness = 1.0f;
					if (const auto* pbr = Member(source, "pbrMetallicRoughness")) {
						float color[4] = { 1, 1, 1, 1 };
						ReadFloats(*pbr, "baseColorFactor", color, 4);
						material.BaseColor = Color(color[0], color[1], color[2], color[3]);
						material.Metallic = scalar(*pbr, "metallicFactor", 1);
						material.Roughness = scalar(*pbr, "roughnessFactor", 1);
						if (!texture(*pbr, "baseColorTexture", imported.Textures[0]) || !texture(*pbr, "metallicRoughnessTexture", imported.Textures[2])) return false;
					}
					float emissive[3] = {};
					ReadFloats(source, "emissiveFactor", emissive, 3);
					material.EmissiveColor = Color(emissive[0], emissive[1], emissive[2], 1);
					if (!texture(source, "normalTexture", imported.Textures[1]) || !texture(source, "emissiveTexture", imported.Textures[3])
						|| !texture(source, "occlusionTexture", imported.Textures[4])) return false;
					if (const auto* normal = Member(source, "normalTexture")) material.NormalScale = scalar(*normal, "scale", 1, std::numeric_limits<float>::max());
					if (const auto* occlusion = Member(source, "occlusionTexture")) material.OcclusionStrength = scalar(*occlusion, "strength", 1);
					const std::string alpha = StringMember(source, "alphaMode");
					if (alpha == "MASK") material.Surface = MaterialSurface::Cutout;
					else if (alpha == "BLEND") material.Surface = MaterialSurface::Transparent;
					else if (!alpha.empty() && alpha != "OPAQUE") return Fail("unsupported alphaMode '" + alpha + "'");
					material.AlphaCutoff = scalar(source, "alphaCutoff", 0.5f);
					if (const auto* sided = Member(source, "doubleSided")) material.DoubleSided = sided->AsBoolOr(false);
					if (const auto* extensions = Member(source, "extensions"); extensions && Member(*extensions, "KHR_materials_unlit")) material.Lit = false;
					m_Materials.push_back(std::move(imported));
				}
				// glTF's implicit material differs from Funke's historical material defaults.
				ImportedMeshMaterial fallback;
				fallback.Key = "default";
				fallback.Surface.Metallic = fallback.Surface.Roughness = 1.0f;
				fallback.Surface.LinearColorFactors = true;
				m_Materials.push_back(std::move(fallback));
				return true;
			}

			bool LoadNodes() {
				const Value::Array& nodes = ArrayMember(m_Root, "nodes");
				if (nodes.size() > k_MaxAssetNodes) return Fail("glTF exceeds the node limit");
				m_Data->Nodes.resize(nodes.size());
				for (size_t i = 0; i < nodes.size(); ++i) {
					SkeletonNode& node = m_Data->Nodes[i];
					node.Name = StringMember(nodes[i], "name");
					if (node.Name.empty()) node.Name = "Node " + std::to_string(i);
					float matrix[16];
					if (ReadFloats(nodes[i], "matrix", matrix, 16)) {
						const glm::mat4 m = glm::make_mat4(matrix);
						node.Translation = glm::vec3(m[3]);
						node.Scale = { glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2])) };
						glm::mat3 rotation(glm::vec3(m[0]) / std::max(node.Scale.x, 1e-12f), glm::vec3(m[1]) / std::max(node.Scale.y, 1e-12f),
							glm::vec3(m[2]) / std::max(node.Scale.z, 1e-12f));
						if (glm::determinant(rotation) < 0.0f) {
							node.Scale.x = -node.Scale.x;
							rotation[0] = -rotation[0];
						}
						node.Rotation = glm::normalize(glm::quat_cast(rotation));
					}
					else {
						float t[3] = { 0.0f, 0.0f, 0.0f };
						float r[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
						float s[3] = { 1.0f, 1.0f, 1.0f };
						ReadFloats(nodes[i], "translation", t, 3);
						ReadFloats(nodes[i], "rotation", r, 4);
						ReadFloats(nodes[i], "scale", s, 3);
						node.Translation = { t[0], t[1], t[2] };
						node.Rotation = glm::normalize(glm::quat(r[3], r[0], r[1], r[2]));
						node.Scale = { s[0], s[1], s[2] };
					}
				}
				for (size_t i = 0; i < nodes.size(); ++i) {
					for (const Value& child : ArrayMember(nodes[i], "children")) {
						const int64_t c = child.AsInt64Or(-1);
						if (c < 0 || static_cast<size_t>(c) >= nodes.size() || m_Data->Nodes[static_cast<size_t>(c)].Parent >= 0 || static_cast<size_t>(c) == i) {
							return Fail("node " + std::to_string(i) + " has an invalid child");
						}
						m_Data->Nodes[static_cast<size_t>(c)].Parent = static_cast<int32_t>(i);
					}
				}
				std::vector<std::vector<uint32_t>> children(nodes.size());
				std::deque<uint32_t> queue;
				for (size_t i = 0; i < nodes.size(); ++i) {
					const int32_t parent = m_Data->Nodes[i].Parent;
					if (parent < 0) queue.push_back(static_cast<uint32_t>(i));
					else children[static_cast<size_t>(parent)].push_back(static_cast<uint32_t>(i));
				}
				while (!queue.empty()) {
					const uint32_t index = queue.front();
					queue.pop_front();
					m_Data->NodeOrder.push_back(index);
					for (uint32_t child : children[index]) queue.push_back(child);
				}
				if (m_Data->NodeOrder.size() != nodes.size()) return Fail("the node hierarchy contains a cycle");
				return true;
			}

			bool LoadSkins() {
				for (const Value& skin : ArrayMember(m_Root, "skins")) {
					const Value::Array& joints = ArrayMember(skin, "joints");
					if (joints.size() > k_MaxAssetJoints - m_Data->Joints.size()) return Fail("glTF exceeds the joint limit");
					m_SkinBase.push_back(static_cast<uint32_t>(m_Data->Joints.size()));
					std::vector<double> inverseBind;
					int components = 0;
					if (const Value* accessor = Member(skin, "inverseBindMatrices")) {
						if (!ReadAccessor(accessor->AsInt64Or(-1), false, inverseBind, components)) return false;
						if (components != 16 || inverseBind.size() < joints.size() * 16) return Fail("a skin's inverseBindMatrices do not match its joints");
					}
					for (size_t j = 0; j < joints.size(); ++j) {
						const int64_t node = joints[j].AsInt64Or(-1);
						if (node < 0 || static_cast<size_t>(node) >= m_Data->Nodes.size()) return Fail("a skin references a missing joint node");
						SkinJoint joint;
						joint.Node = static_cast<uint32_t>(node);
						if (!inverseBind.empty()) {
							float m[16];
							for (int k = 0; k < 16; ++k) m[k] = static_cast<float>(inverseBind[j * 16 + static_cast<size_t>(k)]);
							joint.InverseBind = glm::make_mat4(m);
						}
						m_Data->Joints.push_back(joint);
					}
					m_SkinJointCount.push_back(static_cast<uint32_t>(joints.size()));
				}
				return true;
			}

			bool RigidJoint(uint32_t node, uint32_t& out) {
				if (const auto it = m_RigidJoints.find(node); it != m_RigidJoints.end()) {
					out = it->second;
					return true;
				}
				if (m_Data->Joints.size() >= k_MaxAssetJoints) return Fail("glTF exceeds the joint limit");
				out = static_cast<uint32_t>(m_Data->Joints.size());
				m_RigidJoints.emplace(node, out);
				m_Data->Joints.push_back({ node, glm::mat4(1.0f) });
				return true;
			}

			bool LoadMeshes() {
				const Value::Array& nodes = ArrayMember(m_Root, "nodes");
				const Value::Array& meshes = ArrayMember(m_Root, "meshes");
				for (uint32_t nodeIndex : m_Data->NodeOrder) {
					const Value& node = nodes[nodeIndex];
					const int64_t meshIndex = IntMember(node, "mesh", -1);
					if (meshIndex < 0) continue;
					if (static_cast<size_t>(meshIndex) >= meshes.size()) return Fail("node " + std::to_string(nodeIndex) + " references a missing mesh");
					const int64_t skin = IntMember(node, "skin", -1);
					if (skin >= static_cast<int64_t>(m_SkinBase.size())) return Fail("node " + std::to_string(nodeIndex) + " references a missing skin");
					const Value& mesh = meshes[static_cast<size_t>(meshIndex)];
					AddMorphTargets(node, mesh, nodeIndex);
					for (const Value& primitive : ArrayMember(mesh, "primitives")) {
						if (!LoadPrimitive(primitive, nodeIndex, skin)) return false;
					}
				}
				return true;
			}

			// The model still loads and draws its base shape; the reason lands in the log.
			void DropMorphTargets(const std::string& reason) {
				FNK_CORE_ERROR_TAG("Mesh", "glTF morph targets are left out: {}", reason);
				m_MorphsDropped = true;
				m_Morphs.clear();
				m_Data->MorphTargets.clear();
				m_Data->MorphDeltas.clear();
				m_Data->VertexMorphs.clear();
			}

			void AddMorphTargets(const Value& node, const Value& mesh, uint32_t nodeIndex) {
				if (m_MorphsDropped) return;
				size_t count = 0;
				for (const Value& primitive : ArrayMember(mesh, "primitives")) count = std::max(count, ArrayMember(primitive, "targets").size());
				if (count == 0) return;
				const size_t first = m_Data->MorphTargets.size();
				if (count > k_MaxMorphTargets - first) {
					DropMorphTargets("more than " + std::to_string(k_MaxMorphTargets) + " targets");
					return;
				}
				const Value* extras = Member(mesh, "extras");
				static const Value::Array s_NoNames;
				const Value::Array& names = extras ? ArrayMember(*extras, "targetNames") : s_NoNames;
				const Value::Array& nodeWeights = ArrayMember(node, "weights");
				const Value::Array& weights = nodeWeights.empty() ? ArrayMember(mesh, "weights") : nodeWeights;
				for (size_t i = 0; i < count; ++i) {
					MorphTarget target;
					if (i < names.size() && names[i].IsString()) target.Name = names[i].AsStringOr("");
					if (target.Name.empty()) target.Name = "Morph " + std::to_string(i);
					target.Node = nodeIndex;
					if (i < weights.size()) target.DefaultWeight = static_cast<float>(weights[i].AsDoubleOr(0.0));
					if (!std::isfinite(target.DefaultWeight)) target.DefaultWeight = 0.0f;
					m_Data->MorphTargets.push_back(std::move(target));
				}
				m_Morphs[nodeIndex] = { static_cast<uint32_t>(first), static_cast<uint32_t>(count) };
			}

			// local is the primitive before skinning, its vertices start at base.
			bool LoadMorphDeltas(const Value& primitive, uint32_t node, const PrimitiveMeshData& local, size_t base, bool generatedNormals, bool hasTangents) {
				const auto slots = m_Morphs.find(node);
				if (slots == m_Morphs.end()) return true;
				const Value::Array& targets = ArrayMember(primitive, "targets");
				const size_t vertexCount = local.Vertices.size();
				std::vector<VertexMorphDelta> deltas;
				PrimitiveMeshData morphed;
				for (size_t t = 0; t < targets.size() && t < slots->second.Count; ++t) {
					const size_t before = m_DecodedAccessorBytes;
					std::vector<double> parts[3];
					static constexpr const char* k_Attributes[3] = { "POSITION", "NORMAL", "TANGENT" };
					for (int part = 0; part < 3; ++part) {
						const Value* accessor = Member(targets[t], k_Attributes[part]);
						if (!accessor || (part == 1 && generatedNormals) || (part == 2 && !hasTangents)) continue;
						int components = 0;
						if (!ReadAccessor(accessor->AsInt64Or(-1), false, parts[part], components)) return false;
						if (components != 3 || parts[part].size() != vertexCount * 3) {
							return Fail(std::string("morph target ") + k_Attributes[part] + " does not match its primitive");
						}
					}
					m_DecodedMorphBytes += m_DecodedAccessorBytes - before;
					m_DecodedAccessorBytes = before;
					if (m_DecodedMorphBytes > k_MaxAssetDecodedMorphBytes) {
						DropMorphTargets("the decoded data exceeds the import budget");
						return true;
					}
					// Without authored normals the morphed shape gets its own generated ones (glTF 3.7.2.2).
					if (generatedNormals && !parts[0].empty()) {
						morphed = local;
						for (size_t v = 0; v < vertexCount; ++v) {
							for (size_t k = 0; k < 3; ++k) morphed.Vertices[v].Position[k] += static_cast<float>(parts[0][v * 3 + k]);
						}
						RecalculateNormals(morphed);
						parts[1].resize(vertexCount * 3);
						for (size_t v = 0; v < vertexCount; ++v) {
							for (size_t k = 0; k < 3; ++k) parts[1][v * 3 + k] = double(morphed.Vertices[v].Normal[k]) - local.Vertices[v].Normal[k];
						}
					}
					for (size_t v = 0; v < vertexCount; ++v) {
						VertexMorphDelta delta;
						bool changes = false;
						float* outputs[3] = { delta.Delta.Position, delta.Delta.Normal, delta.Delta.Tangent };
						for (int part = 0; part < 3; ++part) {
							if (parts[part].empty()) continue;
							for (size_t k = 0; k < 3; ++k) {
								const float value = static_cast<float>(parts[part][v * 3 + k]);
								outputs[part][k] = value;
								changes |= value != 0.0f;
							}
						}
						if (!changes) continue;
						if (m_Data->MorphDeltas.size() + deltas.size() >= k_MaxMorphDeltas) {
							DropMorphTargets("more than " + std::to_string(k_MaxMorphDeltas) + " changed vertices");
							return true;
						}
						delta.Vertex = static_cast<uint32_t>(base + v);
						delta.Delta.Target = slots->second.First + static_cast<uint32_t>(t);
						deltas.push_back(delta);
					}
				}
				SkeletalAnimation::AppendMorphDeltas(*m_Data, static_cast<uint32_t>(base), static_cast<uint32_t>(vertexCount), deltas);
				return true;
			}

			bool LoadPrimitive(const Value& primitive, uint32_t node, int64_t skin) {
				const int64_t mode = IntMember(primitive, "mode", 4);
				if (mode != 4 && mode != 5 && mode != 6) return true;
				const Value* attributes = Member(primitive, "attributes");
				const Value* positionAccessor = attributes ? Member(*attributes, "POSITION") : nullptr;
				if (!positionAccessor) return true;

				std::vector<double> positions, normals, uvs, tangents, joints, weights, indices;
				int components = 0;
				if (!ReadAccessor(positionAccessor->AsInt64Or(-1), false, positions, components)) return false;
				if (components != 3) return Fail("POSITION must be VEC3");
				const size_t vertexCount = positions.size() / 3;
				if (vertexCount > k_MaxAssetVertices - m_Data->BindVertices.size()) return Fail("glTF exceeds the vertex limit");
				auto readOptional = [&](const char* name, bool raw, std::vector<double>& out, int expected) {
					const Value* accessor = Member(*attributes, name);
					if (!accessor) return true;
					int c = 0;
					if (!ReadAccessor(accessor->AsInt64Or(-1), raw, out, c)) return false;
					if (c != expected || out.size() != vertexCount * static_cast<size_t>(expected)) {
						out.clear();
						FNK_CORE_WARN_TAG("Mesh", "glTF attribute {} has an unexpected layout and is ignored", name);
					}
					return true;
				};
				if (!readOptional("NORMAL", false, normals, 3) || !readOptional("TEXCOORD_0", false, uvs, 2)
					|| !readOptional("TANGENT", false, tangents, 4) || !readOptional("JOINTS_0", true, joints, 4) || !readOptional("WEIGHTS_0", false, weights, 4)) {
					return false;
				}

				std::vector<uint32_t> source;
				if (const Value* accessor = Member(primitive, "indices")) {
					if (!ReadAccessor(accessor->AsInt64Or(-1), true, indices, components)) return false;
					source.reserve(indices.size());
					for (double i : indices) {
						if (i < 0.0 || i >= static_cast<double>(vertexCount)) return Fail("a primitive index is out of range");
						source.push_back(static_cast<uint32_t>(i));
					}
				}
				else {
					for (size_t i = 0; i < vertexCount; ++i) source.push_back(static_cast<uint32_t>(i));
				}
				const size_t generatedIndexCount = mode == 4 ? source.size() - source.size() % 3
					: (source.size() < 3 ? 0 : (source.size() - 2) * 3);
				if (generatedIndexCount > k_MaxAssetIndices - m_Indices.size()) return Fail("glTF exceeds the index limit");

				PrimitiveMeshData local;
				local.Vertices.resize(vertexCount);
				local.Indices.reserve(generatedIndexCount);
				for (size_t v = 0; v < vertexCount; ++v) {
					MeshVertex& vertex = local.Vertices[v];
					for (int k = 0; k < 3; ++k) {
						vertex.Position[k] = static_cast<float>(positions[v * 3 + static_cast<size_t>(k)]);
						vertex.Normal[k] = normals.empty() ? 0.0f : static_cast<float>(normals[v * 3 + static_cast<size_t>(k)]);
					}
					// glTF and the engine both put the UV origin top-left.
					vertex.UV[0] = uvs.empty() ? 0.0f : static_cast<float>(uvs[v * 2]);
					vertex.UV[1] = uvs.empty() ? 0.0f : static_cast<float>(uvs[v * 2 + 1]);
					if (!tangents.empty()) for (int k = 0; k < 4; ++k) vertex.Tangent[k] = static_cast<float>(tangents[v * 4 + k]);
				}
				if (mode == 4) {
					for (size_t i = 0; i + 2 < source.size(); i += 3) local.Indices.insert(local.Indices.end(), { source[i], source[i + 1], source[i + 2] });
				}
				else if (mode == 5) {
					for (size_t i = 0; i + 2 < source.size(); ++i) {
						if (i % 2 == 0) local.Indices.insert(local.Indices.end(), { source[i], source[i + 1], source[i + 2] });
						else local.Indices.insert(local.Indices.end(), { source[i + 1], source[i], source[i + 2] });
					}
				}
				else {
					for (size_t i = 1; i + 1 < source.size(); ++i) local.Indices.insert(local.Indices.end(), { source[0], source[i], source[i + 1] });
				}
				if (local.Indices.empty()) return true;
				if (normals.empty()) RecalculateNormals(local);

				const size_t base = m_Data->BindVertices.size();
				if (base + vertexCount > std::numeric_limits<uint32_t>::max()) return Fail("too many vertices");
				const bool skinned = skin >= 0 && !joints.empty() && !weights.empty();
				uint32_t rigid = 0;
				if (!skinned && !RigidJoint(node, rigid)) return false;
				for (size_t v = 0; v < vertexCount; ++v) {
					std::array<uint16_t, 4> influence{ static_cast<uint16_t>(rigid), 0, 0, 0 };
					glm::vec4 weight(1.0f, 0.0f, 0.0f, 0.0f);
					if (skinned) {
						const uint32_t skinBase = m_SkinBase[static_cast<size_t>(skin)];
						const uint32_t skinCount = m_SkinJointCount[static_cast<size_t>(skin)];
						float sum = 0.0f;
						for (int k = 0; k < 4; ++k) {
							const double j = joints[v * 4 + static_cast<size_t>(k)];
							const float w = std::max(static_cast<float>(weights[v * 4 + static_cast<size_t>(k)]), 0.0f);
							if (j < 0.0 || j >= skinCount) {
								weight[k] = 0.0f;
								continue;
							}
							influence[k] = static_cast<uint16_t>(skinBase + static_cast<uint32_t>(j));
							weight[k] = w;
							sum += w;
						}
						if (sum > 1e-6f) {
							weight /= sum;
						}
						else {
							uint32_t fallback = 0;
							if (!RigidJoint(node, fallback)) return false;
							influence = { static_cast<uint16_t>(fallback), 0, 0, 0 };
							weight = { 1.0f, 0.0f, 0.0f, 0.0f };
						}
					}
					m_Data->VertexJoints.push_back(influence);
					m_Data->VertexWeights.push_back(weight);
				}
				m_Data->BindVertices.insert(m_Data->BindVertices.end(), local.Vertices.begin(), local.Vertices.end());
				if (!LoadMorphDeltas(primitive, node, local, base, normals.empty(), !tangents.empty())) return false;
				const int64_t material = IntMember(primitive, "material", -1);
				if (material < -1 || (material >= 0 && static_cast<size_t>(material) >= m_Materials.size() - 1)) return Fail("invalid primitive material index");
				if (local.Indices.size() > std::numeric_limits<uint32_t>::max() - m_Indices.size()) return Fail("too many indices");
				m_Submeshes.push_back({ static_cast<uint32_t>(m_Indices.size()), static_cast<uint32_t>(local.Indices.size()),
					material < 0 ? static_cast<uint32_t>(m_Materials.size() - 1) : static_cast<uint32_t>(material) });
				for (uint32_t index : local.Indices) m_Indices.push_back(static_cast<uint32_t>(base) + index);
				if (m_Data->Joints.size() > std::numeric_limits<uint16_t>::max()) return Fail("too many joints");
				return true;
			}

			bool LoadAnimations() {
				const Value::Array& animations = ArrayMember(m_Root, "animations");
				for (size_t a = 0; a < animations.size(); ++a) {
					SkeletalClip clip;
					clip.Name = StringMember(animations[a], "name");
					if (clip.Name.empty()) clip.Name = "Animation " + std::to_string(a);
					const Value::Array& samplers = ArrayMember(animations[a], "samplers");
					for (const Value& channelJson : ArrayMember(animations[a], "channels")) {
						const Value* target = Member(channelJson, "target");
						if (!target) continue;
						const int64_t node = IntMember(*target, "node", -1);
						const std::string path = StringMember(*target, "path");
						if (node < 0 || static_cast<size_t>(node) >= m_Data->Nodes.size()) continue;
						SkeletalChannel channel;
						channel.Node = static_cast<uint32_t>(node);
						int expected = 3;
						const bool morph = path == "weights";
						if (morph) {
							if (!m_Morphs.contains(channel.Node)) continue;
							expected = 1;
						}
						else if (path == "translation") channel.Property = AnimatedProperty::Translation;
						else if (path == "rotation") { channel.Property = AnimatedProperty::Rotation; expected = 4; }
						else if (path == "scale") channel.Property = AnimatedProperty::Scale;
						else continue;

						const int64_t samplerIndex = IntMember(channelJson, "sampler", -1);
						if (samplerIndex < 0 || static_cast<size_t>(samplerIndex) >= samplers.size()) return Fail("an animation channel has no sampler");
						const Value& sampler = samplers[static_cast<size_t>(samplerIndex)];
						const std::string interpolation = StringMember(sampler, "interpolation");
						if (interpolation == "STEP") channel.Interpolation = KeyframeInterpolation::Step;
						else if (interpolation == "CUBICSPLINE") channel.Interpolation = KeyframeInterpolation::CubicSpline;

						std::vector<double> times, values;
						int components = 0;
						if (!ReadAccessor(IntMember(sampler, "input", -1), false, times, components)) return false;
						if (components != 1 || times.empty()) return Fail("animation '" + clip.Name + "' needs scalar key times");
						channel.Times.reserve(times.size());
						for (double t : times) {
							const float time = static_cast<float>(t);
							if (!std::isfinite(time) || time < 0 || (!channel.Times.empty() && time <= channel.Times.back()))
								return Fail("animation '" + clip.Name + "' key times must be finite, non-negative and strictly increasing");
							channel.Times.push_back(time);
						}
						if (!ReadAccessor(IntMember(sampler, "output", -1), false, values, components)) return false;
						const size_t perKey = (channel.Interpolation == KeyframeInterpolation::CubicSpline ? 3 : 1)
							* (morph ? static_cast<size_t>(m_Morphs[channel.Node].Count) : 1);
						if (components != expected || values.size() != times.size() * perKey * static_cast<size_t>(expected)) {
							FNK_CORE_WARN_TAG("Mesh", "glTF animation '{}' has a channel whose keys don't match; skipped", clip.Name);
							continue;
						}
						const size_t samples = morph ? values.size() : times.size();
						if (samples > k_MaxAssetAnimationSamples - m_AnimationSamples) return Fail("glTF exceeds the animation sample limit");
						m_AnimationSamples += samples;
						if (morph) {
							const MorphRange slots = m_Morphs[channel.Node];
							clip.Duration = std::max(clip.Duration, channel.Times.back());
							clip.MorphChannels.push_back({ slots.First, slots.Count, channel.Interpolation, std::move(channel.Times),
								std::vector<float>(values.begin(), values.end()) });
							continue;
						}
						channel.Values.reserve(values.size() / static_cast<size_t>(expected));
						for (size_t i = 0; i < values.size(); i += static_cast<size_t>(expected)) {
							channel.Values.emplace_back(static_cast<float>(values[i]), static_cast<float>(values[i + 1]), static_cast<float>(values[i + 2]),
								expected == 4 ? static_cast<float>(values[i + 3]) : 0.0f);
						}
						clip.Duration = std::max(clip.Duration, channel.Times.back());
						clip.Channels.push_back(std::move(channel));
					}
					if (!clip.Channels.empty() || !clip.MorphChannels.empty()) m_Data->Clips.push_back(std::move(clip));
				}
				return true;
			}

			bool Finish(MeshAsset& out) {
				std::vector<glm::mat4> nodeModel;
				std::vector<glm::mat4> joints;
				SkeletalAnimation::EvaluatePose(*m_Data, {}, nodeModel);
				SkeletalAnimation::ComputeJointMatrices(*m_Data, nodeModel, joints);
				SkeletalAnimation::SkinVertices(*m_Data, joints, out.Data.Vertices);
				SkeletalAnimation::ComputeJointBounds(*m_Data);
				out.Data.Indices = std::move(m_Indices);
				out.Submeshes = std::move(m_Submeshes);
				out.Materials = std::move(m_Materials);
				out.Textures = std::move(m_Textures);
				// Static models need no skeleton at runtime.
				if (!m_SkinBase.empty() || !m_Data->Clips.empty() || !m_Data->MorphTargets.empty()) out.Skin = std::move(m_Data);
				return true;
			}

			const GltfExternalReader& m_ReadExternal;
			std::string& m_Error;
			Value m_Root;
			std::vector<std::vector<uint8_t>> m_Buffers;
			std::shared_ptr<SkinnedMeshData> m_Data = std::make_shared<SkinnedMeshData>();
			std::vector<uint32_t> m_SkinBase;
			std::vector<uint32_t> m_SkinJointCount;
			std::unordered_map<uint32_t, uint32_t> m_RigidJoints;
			// Mesh node -> its slots in MorphTargets.
			std::unordered_map<uint32_t, MorphRange> m_Morphs;
			bool m_MorphsDropped = false;
			size_t m_DecodedMorphBytes = 0;
			std::vector<uint32_t> m_Indices;
			std::vector<MeshSubmesh> m_Submeshes;
			std::vector<ImportedMeshMaterial> m_Materials;
			std::vector<ImportedMeshTexture> m_Textures;
			size_t m_DecodedAccessorBytes = 0;
			size_t m_AnimationSamples = 0;
		};

		struct ImportedFiles {
			std::vector<std::string> Paths;
			bool Reserve(const std::string& path) {
				auto available = [](const std::string& name) {
					std::error_code ec;
					return std::filesystem::symlink_status(Path::FromUtf8(name), ec).type() == std::filesystem::file_type::not_found;
				};
				if (!available(path) || !available(path + ".meta")) return false;
				Paths.push_back(path);
				return true;
			}
			~ImportedFiles() {
				for (const auto& path : Paths) {
					AssetRegistry::ForgetAssetPathIncremental(path);
					std::error_code ec;
					std::filesystem::remove(Path::FromUtf8(path + ".meta"), ec);
					std::filesystem::remove(Path::FromUtf8(path), ec);
				}
			}
		};

		Entity SceneNode(Scene& scene, const std::string& name) {
			auto node = scene.CreateEmptyEntity();
			node.AddComponent<NameComponent>(name);
			node.AddComponent<Transform3DComponent>();
			return node;
		}

		float Number(const Value& object, const char* name, float fallback) {
			const auto* member = Member(object, name);
			return member ? static_cast<float>(member->AsDoubleOr(fallback)) : fallback;
		}

		bool AddCamera(Scene& scene, Entity parent, const Value& camera) {
			const auto type = StringMember(camera, "type");
			const auto* settings = Member(camera, type);
			if (!settings || (type != "orthographic" && type != "perspective")) return false;
			auto child = SceneNode(scene, "Camera");
			child.SetParent(parent);
			child.SetEnabled(false);
			auto& component = child.AddComponent<Camera3DComponent>();
			component.NearClip = Number(*settings, "znear", -1);
			component.FarClip = Number(*settings, "zfar", 1000);
			if (component.NearClip < 0 || !(component.FarClip > component.NearClip)) return false;
			if (type == "orthographic") {
				component.Projection = CameraProjection::Orthographic;
				component.OrthographicSize = Number(*settings, "ymag", 0);
				return component.OrthographicSize > 0;
			}
			component.FieldOfView = glm::degrees(Number(*settings, "yfov", 0));
			return component.NearClip > 0 && component.FieldOfView > 0 && component.FieldOfView < 180;
		}

		bool AddLight(Scene& scene, Entity parent, const Value& light) {
			auto child = SceneNode(scene, "Light");
			child.SetParent(parent);
			child.SetEnabled(false);
			float rgb[] = { 1, 1, 1 };
			ReadFloats(light, "color", rgb, 3);
			auto configure = [&](auto& component) {
				component.Intensity = Number(light, "intensity", 1);
				const auto srgb = [](float x) { return x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f; };
				component.Color = Color(srgb(rgb[0]), srgb(rgb[1]), srgb(rgb[2]), 1);
				component.CastShadows = false;
			};
			const auto type = StringMember(light, "type");
			if (type == "directional") {
				auto& sun = child.AddComponent<DirectionalLightComponent>();
				configure(sun);
				sun.Ambient = Color::Black();
			} else if (type == "point") {
				auto& point = child.AddComponent<PointLightComponent>();
				configure(point);
				point.Range = Number(light, "range", point.Range);
			} else if (type == "spot") {
				auto& spot = child.AddComponent<SpotLightComponent>();
				configure(spot);
				spot.Range = Number(light, "range", spot.Range);
				spot.InnerAngle = 0;
				spot.OuterAngle = 45;
				if (auto* cone = Member(light, "spot")) {
					spot.InnerAngle = glm::degrees(Number(*cone, "innerConeAngle", 0));
					spot.OuterAngle = glm::degrees(Number(*cone, "outerConeAngle", glm::radians(45.0f)));
				}
			} else return false;
			return true;
		}

		bool Importer::BuildPrefab(std::span<const uint8_t> bytes, const std::string& destination, const GltfBeforeWrite& beforeWrite) {
			std::span<const uint8_t> binary;
			if (!ReadDocument(bytes, binary) || !LoadNodes()) return false;
			for (const auto& ext : ArrayMember(m_Root, "extensionsRequired")) {
				if (ext.AsStringOr() != "KHR_lights_punctual" && ext.AsStringOr() != "KHR_materials_unlit")
					return Fail("Unsupported required extension " + ext.AsStringOr());
			}
			if (!ArrayMember(m_Root, "animations").empty() || !ArrayMember(m_Root, "skins").empty())
				return Fail("Scene import supports static nodes. Use the animated mesh importer for skins and clips.");
			const auto& nodes = ArrayMember(m_Root, "nodes");
			const auto& scenes = ArrayMember(m_Root, "scenes");
			const auto& cameras = ArrayMember(m_Root, "cameras");
			const auto* extensions = Member(m_Root, "extensions");
			const auto* punctual = extensions ? Member(*extensions, "KHR_lights_punctual") : nullptr;
			std::vector<bool> included(nodes.size(), false);
			if (!scenes.empty()) {
				const auto index = static_cast<size_t>(IntMember(m_Root, "scene", 0));
				if (index >= scenes.size()) return Fail("Invalid default scene");
				for (const auto& node : ArrayMember(scenes[index], "nodes")) {
					const auto i = static_cast<size_t>(node.AsInt64Or(-1));
					if (i >= nodes.size() || m_Data->Nodes[i].Parent >= 0) return Fail("Invalid scene root");
					included[i] = true;
				}
			}
			auto scene = Scene::CreateDetachedScene("glTF import");
			const auto path = Path::FromUtf8(destination);
			const std::string stem = Path::ToUtf8(path.stem());
			auto root = SceneNode(*scene, stem);
			std::unordered_map<uint32_t, Entity> entities;
			std::unordered_map<size_t, uint64_t> meshes;
			std::vector<std::pair<Entity, size_t>> instances;
			std::vector<std::string> paths{destination};
			for (uint32_t i : m_Data->NodeOrder) {
				const auto& local = m_Data->Nodes[i];
				if (local.Parent >= 0 ? !entities.contains(local.Parent) : !scenes.empty() && !included[i]) continue;
				auto entity = SceneNode(*scene, local.Name);
				entities.emplace(i, entity);
				entity.SetParent(local.Parent < 0 ? root : entities.at(local.Parent));
				auto& transform = entity.GetComponent<Transform3DComponent>();
				transform.Position = local.Translation;
				transform.SetLocalRotationQuat(local.Rotation);
				transform.Scale = local.Scale;
				const auto& node = nodes[i];
				if (Member(node, "camera")) {
					const size_t c = static_cast<size_t>(IntMember(node, "camera", -1));
					if (c >= cameras.size() || !AddCamera(*scene, entity, cameras[c])) return Fail("Invalid camera on " + local.Name);
				}
				const auto* ext = Member(node, "extensions");
				if (const auto* ref = ext ? Member(*ext, "KHR_lights_punctual") : nullptr) {
					const size_t l = static_cast<size_t>(IntMember(*ref, "light", -1));
					if (!punctual || l >= ArrayMember(*punctual, "lights").size()
						|| !AddLight(*scene, entity, ArrayMember(*punctual, "lights")[l])) return Fail("Invalid light on " + local.Name);
				}
				if (!Member(node, "mesh")) continue;
				const size_t mesh = static_cast<size_t>(IntMember(node, "mesh", -1));
				const auto& definitions = ArrayMember(m_Root, "meshes");
				if (mesh >= definitions.size()) return Fail("Invalid mesh on " + local.Name);
				instances.emplace_back(entity, mesh);
				if (meshes.emplace(mesh, 0).second) {
					paths.push_back(Path::ToUtf8(path.parent_path() / Path::FromUtf8(stem + ".mesh-" + std::to_string(mesh)
						+ (binary.empty() ? ".gltf" : ".glb"))));
				}
			}
			if (entities.empty()) return Fail("Cannot import an empty scene");
			if (beforeWrite && !beforeWrite(paths)) return Fail("Cannot prepare the import destinations");
			ImportedFiles created;
			size_t remaining = 512u * 1024 * 1024;
			size_t nextPath = 1;
			for (auto& [entity, mesh] : instances) {
				auto& meshId = meshes.at(mesh);
				if (!meshId) {
					const auto& definitions = ArrayMember(m_Root, "meshes");
					// Keep the original buffers, texture URIs and material indices. Each shared mesh gets one identity node.
					Value document = Value::MakeObject();
					for (const auto& [key, value] : m_Root.GetMembers()) {
						if (key == "asset" || key == "buffers" || key == "bufferViews" || key == "accessors"
							|| key == "materials" || key == "textures" || key == "images" || key == "samplers")
							document.AddMember(key, value);
					}
					Value single = Value::MakeArray();
					single.Append(definitions[mesh]);
					document.AddMember("meshes", std::move(single));
					document.AddMember("nodes", Json::Parse(R"([{"mesh":0}])"));
					document.AddMember("scenes", Json::Parse(R"([{"nodes":[0]}])"));
					document.AddMember("scene", Value(0));
					std::string json = Json::Stringify(document);
					if (json.size() + binary.size() + 32 > remaining) return Fail("Scene mesh output exceeds 512 MiB");
					std::vector<uint8_t> data;
					if (!binary.empty()) {
						while (json.size() % 4) json.push_back(' ');
						auto word = [&](uint32_t n) {
							for (unsigned shift = 0; shift < 32; shift += 8) data.push_back(static_cast<uint8_t>(n >> shift));
						};
						word(k_GlbMagic); word(2); word(static_cast<uint32_t>(28 + json.size() + binary.size()));
						word(static_cast<uint32_t>(json.size())); word(k_GlbJsonChunk);
						data.insert(data.end(), json.begin(), json.end());
						word(static_cast<uint32_t>(binary.size())); word(k_GlbBinChunk);
						data.insert(data.end(), binary.begin(), binary.end());
					} else data.assign(json.begin(), json.end());
					remaining -= data.size();
					const auto& output = paths[nextPath++];
					if (!created.Reserve(output)) return Fail("Mesh destination unavailable: " + output);
					MeshAsset check;
					if (!File::WriteAllBytes(output, data) || !MeshLibrary::LoadAssetFromFile(output, check))
						return Fail("Failed to validate " + output);
					const uint64_t guid = AssetRegistry::ImportAssetPathIncremental(output);
					if (!guid) return Fail("Failed to register " + output);
					meshId = guid;
				}
				entity.AddComponent<MeshRendererComponent>().CustomMesh = meshId;
			}
			if (!created.Reserve(destination)) return Fail("Prefab destination already exists or is inaccessible");
			if (!SceneSerializer::SaveEntityToFile(*scene, root.GetHandle(), destination))
				return Fail("Cannot save an empty or invalid scene");
			created.Paths.clear();
			return true;
		}

	}

	bool DecodeBase64(std::string_view text, std::vector<uint8_t>& outBytes) {
		auto decode = [](char c) -> int {
			if (c >= 'A' && c <= 'Z') return c - 'A';
			if (c >= 'a' && c <= 'z') return c - 'a' + 26;
			if (c >= '0' && c <= '9') return c - '0' + 52;
			if (c == '+' || c == '-') return 62;
			if (c == '/' || c == '_') return 63;
			return -1;
		};
		outBytes.clear();
		outBytes.reserve(text.size() / 4 * 3);
		uint32_t accumulator = 0;
		int bits = 0;
		for (char c : text) {
			if (c == '=') break;
			if (c == '\r' || c == '\n' || c == ' ') continue;
			const int value = decode(c);
			if (value < 0) return false;
			accumulator = (accumulator << 6) | static_cast<uint32_t>(value);
			bits += 6;
			if (bits >= 8) {
				bits -= 8;
				outBytes.push_back(static_cast<uint8_t>((accumulator >> bits) & 0xFF));
			}
		}
		return true;
	}

	bool ImportGltfPrefab(const std::string& source, const std::string& destination, std::string& error,
		const GltfBeforeWrite& beforeWrite) {
		error.clear();
		const auto target = Path::FromUtf8(destination);
		if (target.extension() != ".prefab" || target.parent_path() != Path::FromUtf8(source).parent_path()) {
			error = "Choose a .prefab destination beside the source model";
			return false;
		}
		const GltfExternalReader reader{};
		Importer importer(reader, error);
		return importer.BuildPrefab(File::ReadAllBytes(source), destination, beforeWrite);
	}

	bool ParseGltf(std::span<const uint8_t> bytes, const GltfExternalReader& readExternal, MeshAsset& outAsset, std::string* outError) {
		outAsset = MeshAsset{};
		std::string error;
		Importer importer(readExternal, error);
		if (!importer.Run(bytes, outAsset)) {
			if (outError) *outError = error;
			outAsset = MeshAsset{};
			return false;
		}
		return true;
	}

}
