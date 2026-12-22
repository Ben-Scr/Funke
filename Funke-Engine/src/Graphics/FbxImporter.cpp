#include "pch.hpp"
#include "Graphics/FbxImporter.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "../../../External/ufbx/ufbx.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>

namespace Funke {
	namespace {
		// Limit expanded instances and baked tracks as well as the parser's own allocations.
		constexpr size_t k_MaxVertices = 4u << 20;
		constexpr size_t k_MaxIndices = 12u << 20;
		constexpr size_t k_MaxSamples = 4u << 20;

		std::string Name(ufbx_string value) { return std::string(value.data ? value.data : "", value.length); }

		glm::vec3 Vector(ufbx_vec3 v) { return { float(v.x), float(v.y), float(v.z) }; }

		glm::mat4 Matrix(const ufbx_matrix& m) {
			glm::mat4 result(1.f);
			for (int c = 0; c < 4; ++c) result[c] = glm::vec4(Vector(m.cols[c]), c == 3 ? 1.f : 0.f);
			return result;
		}

		std::string FbxError(const ufbx_error& error) {
			char message[512]{};
			ufbx_format_error(message, sizeof(message), &error);
			return message;
		}

		struct Importer {
			MeshAsset& Asset;
			const FbxExternalReader& Read;
			std::shared_ptr<SkinnedMeshData> Skin = std::make_shared<SkinnedMeshData>();
			std::unordered_map<uint32_t, int32_t> Images{};
			size_t Samples = 0;
			bool Rigged = false;
			bool MorphsDropped = false;
			// Blend channel element -> its targets (one per node that instances the mesh).
			std::unordered_map<uint32_t, std::vector<uint32_t>> Morphs{};

			// The model still loads and draws its base shape; the reason lands in the log.
			void DropMorphs(const char* reason) {
				FNK_CORE_ERROR_TAG("Mesh", "FBX blend shapes are left out: {}", reason);
				MorphsDropped = true;
				Morphs.clear();
				Skin->MorphTargets.clear();
				Skin->MorphDeltas.clear();
				Skin->VertexMorphs.clear();
			}

			// vertices maps this mesh's corners to bind vertices, which start at first.
			void BlendShapes(const ufbx_node& node, const std::vector<uint32_t>& vertices, uint32_t first) {
				const ufbx_mesh& mesh = *node.mesh;
				std::vector<VertexMorphDelta> deltas;
				for (const auto* deformer : mesh.blend_deformers) {
					for (const auto* channel : deformer->channels) {
						const auto* shape = channel->target_shape;
						if (MorphsDropped || !shape) continue;
						if (Skin->MorphTargets.size() >= k_MaxMorphTargets) return DropMorphs("too many targets");
						if (channel->keyframes.count > 1)
							FNK_CORE_WARN_TAG("Mesh", "FBX blend channel '{}' has in-between shapes; only its final shape is used", Name(channel->name));
						const auto target = uint32_t(Skin->MorphTargets.size());
						std::string name = Name(channel->name);
						if (name.empty()) name = Name(shape->name);
						if (name.empty()) name = "Morph " + std::to_string(target);
						const float weight = float(channel->weight);
						Skin->MorphTargets.push_back({ std::move(name), node.typed_id, std::isfinite(weight) ? weight : 0.f });
						Morphs[channel->element_id].push_back(target);
						for (size_t corner = 0; corner < vertices.size(); ++corner) {
							if (vertices[corner] == UINT32_MAX) continue;
							const uint32_t offset = ufbx_get_blend_shape_offset_index(shape, mesh.vertex_indices[corner]);
							if (offset >= shape->num_offsets) continue;
							const auto p = Vector(shape->position_offsets[offset]);
							const auto n = offset < shape->normal_offsets.count ? Vector(shape->normal_offsets[offset]) : glm::vec3(0.f);
							if (p == glm::vec3(0.f) && n == glm::vec3(0.f)) continue;
							if (Skin->MorphDeltas.size() + deltas.size() >= k_MaxMorphDeltas) return DropMorphs("too many changed vertices");
							deltas.push_back({ vertices[corner], { target, { p.x, p.y, p.z }, { n.x, n.y, n.z }, {} } });
						}
					}
				}
				SkeletalAnimation::AppendMorphDeltas(*Skin, first, uint32_t(Skin->BindVertices.size()) - first, deltas);
			}

			int32_t Texture(const ufbx_material_map& map) {
				const auto* file = map.texture;
				if (!file || !map.texture_enabled) return -1;
				auto [it, fresh] = Images.try_emplace(file->typed_id, -1);
				if (!fresh) return it->second;
				std::span<const uint8_t> bytes(static_cast<const uint8_t*>(file->content.data), file->content.size);
				std::vector<uint8_t> external;
				auto path = Name(file->relative_filename);
				std::replace(path.begin(), path.end(), '\\', '/');
				if (bytes.empty()) {
					// Some exporters only store the original workstation's absolute filename.
					if (path.empty()) {
						path = Name(file->absolute_filename);
						path.erase(0, path.find_last_of("/\\") + 1);
					}
					if (Read && !path.empty() && path.find(':') == std::string::npos && path.find('\0') == std::string::npos
						&& Read(path, external)) bytes = external;
				}
				auto image = bytes.empty() ? nullptr : ImageProcessing::Decode(bytes);
				if (!image) {
					FNK_CORE_WARN_TAG("Mesh", "Unavailable FBX texture '{}', using material values", path);
					return -1;
				}
				it->second = static_cast<int32_t>(Asset.Textures.size());
				Asset.Textures.emplace_back().Image = std::move(image);
				return it->second;
			}

			void Materials(const ufbx_scene& scene) {
				std::unordered_map<std::string, size_t> counts;
				for (const auto* m : scene.materials) ++counts[Name(m->name)];
				for (const auto* m : scene.materials) {
					auto& slot = Asset.Materials.emplace_back();
					slot.Name = Name(m->name);
					slot.Key = !slot.Name.empty() && counts[slot.Name] == 1 ? "name:" + slot.Name : "index:" + std::to_string(m->typed_id);
					const auto& p = m->pbr;
					auto& surface = slot.Surface;
					if (p.base_color.has_value) {
						const auto c = Vector(p.base_color.value_vec3) * (p.base_factor.has_value ? float(p.base_factor.value_real) : 1.f);
						surface.BaseColor = { c.x, c.y, c.z, 1.f };
					}
					if (p.opacity.has_value) {
						surface.BaseColor.a = std::clamp(float(p.opacity.value_real), 0.f, 1.f);
						if (surface.BaseColor.a < 1.f) surface.Surface = MaterialSurface::Transparent;
					}
					if (p.roughness.has_value) surface.Roughness = std::clamp(float(p.roughness.value_real), 0.f, 1.f);
					if (p.metalness.has_value) surface.Metallic = std::clamp(float(p.metalness.value_real), 0.f, 1.f);
					if (p.emission_color.has_value) {
						const auto c = Vector(p.emission_color.value_vec3);
						surface.EmissiveColor = { c.x, c.y, c.z, 1.f };
					}
					if (p.emission_factor.has_value) surface.EmissiveIntensity = float(p.emission_factor.value_real);
					surface.DoubleSided = m->features.double_sided.enabled;
					surface.Lit = !m->features.unlit.enabled;
					slot.Textures[0] = Texture(p.base_color);
					slot.Textures[1] = Texture(p.normal_map);
					slot.Textures[3] = Texture(p.emission_color);
					slot.Textures[4] = Texture(p.ambient_occlusion);
				}
			}

			bool Mesh(const ufbx_node& node, uint32_t fallback) {
				const ufbx_mesh& mesh = *node.mesh;
				if (!mesh.num_triangles) return true;
				const auto* skin = mesh.skin_deformers.count ? mesh.skin_deformers[0] : nullptr;
				const size_t clusters = skin ? skin->clusters.count : 0;
				if (Skin->Joints.size() + clusters >= 65535 || mesh.num_indices > k_MaxVertices - Skin->BindVertices.size()
					|| mesh.num_triangles > (k_MaxIndices - Asset.Data.Indices.size()) / 3)
					return false;
				const auto rigid = uint16_t(Skin->Joints.size());
				Skin->Joints.push_back({ node.typed_id, Matrix(node.geometry_to_node) });
				if (skin) {
					Rigged = true;
					for (const auto* cluster : skin->clusters)
						Skin->Joints.push_back({ cluster->bone_node->typed_id, Matrix(cluster->geometry_to_bone) });
				}

				// FBX polygon corners can have their own normals and UVs, even at the same control point.
				std::vector<uint32_t> vertices(mesh.num_indices, UINT32_MAX);
				const auto first = uint32_t(Skin->BindVertices.size());
				auto vertex = [&](uint32_t corner) {
					auto& index = vertices[corner];
					if (index != UINT32_MAX) return index;
					index = uint32_t(Skin->BindVertices.size());
					const auto p = Vector(ufbx_get_vertex_vec3(&mesh.vertex_position, corner));
					const auto n = Vector(ufbx_get_vertex_vec3(&mesh.vertex_normal, corner));
					const auto uv = mesh.vertex_uv.exists ? ufbx_get_vertex_vec2(&mesh.vertex_uv, corner) : ufbx_vec2{};
					Skin->BindVertices.push_back({ { p.x, p.y, p.z }, { n.x, n.y, n.z }, { float(uv.x), 1.f - float(uv.y) } });
					std::array<uint16_t, 4> joints{ rigid };
					glm::vec4 weights(0.f);
					float total = 0;
					const uint32_t point = mesh.vertex_indices[corner];
					if (skin && point < skin->vertices.count) {
						const auto& v = skin->vertices[point];
						for (uint32_t i = 0; i < std::min(v.num_weights, 4u); ++i) {
							const auto& w = skin->weights[v.weight_begin + i];
							joints[i] = uint16_t(rigid + 1 + w.cluster_index);
							weights[i] = float(w.weight);
							total += weights[i];
						}
					}
					if (total > 0) weights /= total;
					else { joints[0] = rigid; weights = { 1, 0, 0, 0 }; }
					Skin->VertexJoints.push_back(joints);
					Skin->VertexWeights.push_back(weights);
					return index;
				};

				const bool mirror = ufbx_matrix_determinant(&node.geometry_to_world) < 0;
				std::vector<uint32_t> corners(mesh.max_face_triangles * 3);
				for (size_t i = 0; i < mesh.faces.count; ++i) {
					const auto face = mesh.faces[i];
					if (face.num_indices < 3) continue;
					const auto count = ufbx_triangulate_face(corners.data(), corners.size(), &mesh, face);
					if (!count) continue;
					const uint32_t local = mesh.face_material.count ? mesh.face_material[i] : 0;
					const uint32_t slot = local < node.materials.count ? node.materials[local]->typed_id : fallback;
					if (slot == Asset.Materials.size()) Asset.Materials.emplace_back().Key = "default";
					auto& ranges = Asset.Submeshes;
					if (ranges.empty() || ranges.back().MaterialIndex != slot)
						ranges.push_back({ uint32_t(Asset.Data.Indices.size()), 0, slot });
					ranges.back().IndexCount += count * 3;
					for (uint32_t t = 0; t < count * 3; t += 3) {
						if (mirror) std::swap(corners[t + 1], corners[t + 2]);
						for (int k = 0; k < 3; ++k) Asset.Data.Indices.push_back(vertex(corners[t + k]));
					}
				}
				BlendShapes(node, vertices, first);
				return true;
			}

			bool Animation(const ufbx_scene& scene, const ufbx_anim_stack& stack, ufbx_error& error) {
				ufbx_bake_opts options{};
				options.trim_start_time = true;
				options.temp_allocator.memory_limit = options.result_allocator.memory_limit = 256u << 20;
				std::unique_ptr<ufbx_baked_anim, decltype(&ufbx_free_baked_anim)> bake(
					ufbx_bake_anim(&scene, stack.anim, &options, &error), ufbx_free_baked_anim);
				if (!bake) return false;
				SkeletalClip clip;
				clip.Name = Name(stack.name);
				if (clip.Name.empty()) clip.Name = "Clip " + std::to_string(stack.typed_id + 1);
				clip.Duration = float(bake->playback_duration);
				for (const auto& node : bake->nodes) {
					Samples += node.translation_keys.count + node.rotation_keys.count + node.scale_keys.count;
					if (Samples > k_MaxSamples) return false;
					auto channel = [&](AnimatedProperty property, const auto& keys, auto convert) {
						if (!keys.count) return;
						auto& track = clip.Channels.emplace_back();
						track.Node = node.typed_id;
						track.Property = property;
						for (const auto& key : keys) {
							const float t = float(key.time);
							if (!track.Times.empty() && t <= track.Times.back()) {
								track.Values.back() = convert(key.value);
								continue;
							}
							track.Times.push_back(t);
							track.Values.push_back(convert(key.value));
						}
					};
					auto vector = [](ufbx_vec3 v) { return glm::vec4(Vector(v), 0.f); };
					channel(AnimatedProperty::Translation, node.translation_keys, vector);
					channel(AnimatedProperty::Scale, node.scale_keys, vector);
					channel(AnimatedProperty::Rotation, node.rotation_keys, [](ufbx_quat q) {
						return glm::vec4(float(q.x), float(q.y), float(q.z), float(q.w));
					});
				}
				for (const auto& element : bake->elements) {
					const auto targets = Morphs.find(element.element_id);
					if (targets == Morphs.end()) continue;
					for (const auto& prop : element.props) {
						if (Name(prop.name) != UFBX_DeformPercent || !prop.keys.count) continue;
						MorphChannel track;
						track.TargetCount = 1;
						for (const auto& key : prop.keys) {
							const float t = float(key.time), weight = float(key.value.x) / 100.f;
							if (!track.Times.empty() && t <= track.Times.back()) { track.Values.back() = weight; continue; }
							track.Times.push_back(t);
							track.Values.push_back(weight);
						}
						Samples += track.Times.size() * targets->second.size();
						if (Samples > k_MaxSamples) return false;
						for (const uint32_t target : targets->second) {
							track.FirstTarget = target;
							clip.MorphChannels.push_back(track);
						}
					}
				}
				if (!clip.Channels.empty() || !clip.MorphChannels.empty()) Skin->Clips.push_back(std::move(clip));
				return true;
			}
		};
	}

	bool ParseFbx(std::span<const uint8_t> bytes, const FbxExternalReader& readExternal, MeshAsset& asset, std::string* error) {
		asset = {};
		if (error) error->clear();
		auto fail = [&](const std::string& reason) {
			if (error) *error = reason;
			asset = {};
			return false;
		};
		ufbx_load_opts options{};
		options.file_format = UFBX_FILE_FORMAT_FBX;
		options.target_axes = ufbx_axes_right_handed_y_up;
		options.target_unit_meters = 1;
		options.generate_missing_normals = true;
		options.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_HELPER_NODES;
		options.node_depth_limit = 512;
		options.temp_allocator.memory_limit = options.result_allocator.memory_limit = 512u << 20;
		ufbx_error detail{};
		std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> scene(
			ufbx_load_memory(bytes.data(), bytes.size(), &options, &detail), ufbx_free_scene);
		if (!scene) return fail(FbxError(detail));
		if (scene->nodes.count > 65536) return fail("FBX exceeds the node limit");
		Importer importer{ asset, readExternal };
		importer.Materials(*scene);
		auto& skin = *importer.Skin;
		for (const auto* node : scene->nodes) {
			const auto& t = node->local_transform;
			const auto q = t.rotation;
			skin.Nodes.push_back({ Name(node->name), node->parent ? int32_t(node->parent->typed_id) : -1,
				Vector(t.translation), { float(q.w), float(q.x), float(q.y), float(q.z) }, Vector(t.scale) });
			skin.NodeOrder.push_back(node->typed_id);
			if (node->mesh && !importer.Mesh(*node, uint32_t(scene->materials.count))) return fail("FBX exceeds mesh or joint limits");
		}
		if (asset.Data.Indices.empty()) return fail("FBX contains no triangle meshes");
		for (const auto* stack : scene->anim_stacks) {
			if (!importer.Animation(*scene, *stack, detail))
				return fail(importer.Samples > k_MaxSamples ? "FBX exceeds the animation sample limit" : FbxError(detail));
		}

		std::vector<glm::mat4> nodes, joints;
		SkeletalAnimation::EvaluatePose(skin, {}, nodes);
		SkeletalAnimation::ComputeJointMatrices(skin, nodes, joints);
		SkeletalAnimation::SkinVertices(skin, joints, asset.Data.Vertices);
		for (const auto& vertex : asset.Data.Vertices) {
			for (float value : vertex.Position) if (!std::isfinite(value)) return fail("non-finite FBX position");
			for (float value : vertex.Normal) if (!std::isfinite(value)) return fail("non-finite FBX normal");
			for (float value : vertex.UV) if (!std::isfinite(value)) return fail("non-finite FBX texture coordinate");
		}
		if (importer.Rigged || !skin.Clips.empty() || !skin.MorphTargets.empty()) {
			SkeletalAnimation::ComputeJointBounds(skin);
			asset.Skin = std::move(importer.Skin);
		}
		return true;
	}
}
