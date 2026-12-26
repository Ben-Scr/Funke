#include "pch.hpp"
#include "Graphics/SkeletalAnimation.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <mutex>
#include <span>
#include <unordered_map>

namespace Funke {
	namespace {
		glm::quat ToQuat(const glm::vec4& v) { return glm::quat(v.w, v.x, v.y, v.z); }

		glm::quat ShortestSlerp(const glm::quat& a, glm::quat b, float t) {
			if (glm::dot(a, b) < 0.0f) b = -b;
			return glm::normalize(glm::slerp(a, b, t));
		}

		glm::vec4 Hermite(const glm::vec4& v0, const glm::vec4& out0, const glm::vec4& in1, const glm::vec4& v1, float t, float dt) {
			const float t2 = t * t;
			const float t3 = t2 * t;
			return (2.0f * t3 - 3.0f * t2 + 1.0f) * v0 + (t3 - 2.0f * t2 + t) * dt * out0
				+ (-2.0f * t3 + 3.0f * t2) * v1 + (t3 - t2) * dt * in1;
		}

		glm::vec4 SampleChannel(const SkeletalChannel& channel, float time) {
			const std::vector<float>& times = channel.Times;
			const bool cubic = channel.Interpolation == KeyframeInterpolation::CubicSpline;
			auto value = [&](size_t key) { return channel.Values[cubic ? key * 3 + 1 : key]; };
			if (time <= times.front()) return value(0);
			if (time >= times.back()) return value(times.size() - 1);

			const size_t next = static_cast<size_t>(std::upper_bound(times.begin(), times.end(), time) - times.begin());
			const size_t prev = next - 1;
			const float span = times[next] - times[prev];
			const float t = span > 0.0f ? (time - times[prev]) / span : 0.0f;
			switch (channel.Interpolation) {
			case KeyframeInterpolation::Step:
				return value(prev);
			case KeyframeInterpolation::CubicSpline:
				return Hermite(value(prev), channel.Values[prev * 3 + 2], channel.Values[next * 3], value(next), t, span);
			case KeyframeInterpolation::Linear:
				break;
			}
			if (channel.Property == AnimatedProperty::Rotation) {
				const glm::quat q = ShortestSlerp(ToQuat(value(prev)), ToQuat(value(next)), t);
				return { q.x, q.y, q.z, q.w };
			}
			return glm::mix(value(prev), value(next), t);
		}

		float MorphWeightOf(const SkinnedMeshData& data, std::span<const float> weights, size_t target) {
			if (target < weights.size()) return weights[target];
			return target < data.MorphTargets.size() ? data.MorphTargets[target].DefaultWeight : 0.0f;
		}

		void SampleMorphChannel(const MorphChannel& channel, float time, std::vector<float>& weights) {
			const std::vector<float>& times = channel.Times;
			const size_t count = channel.TargetCount;
			const bool cubic = channel.Interpolation == KeyframeInterpolation::CubicSpline;
			if (times.empty() || channel.FirstTarget + count > weights.size() || channel.Values.size() < times.size() * count * (cubic ? 3 : 1)) return;
			// part: 0 in-tangent, 1 value, 2 out-tangent.
			auto at = [&](size_t key, size_t part, size_t i) { return channel.Values[(cubic ? key * 3 + part : key) * count + i]; };
			float* out = weights.data() + channel.FirstTarget;
			if (time <= times.front() || time >= times.back()) {
				const size_t key = time <= times.front() ? 0 : times.size() - 1;
				for (size_t i = 0; i < count; ++i) out[i] = at(key, 1, i);
				return;
			}
			const size_t next = static_cast<size_t>(std::upper_bound(times.begin(), times.end(), time) - times.begin());
			const size_t prev = next - 1;
			const float span = times[next] - times[prev];
			const float t = span > 0.0f ? (time - times[prev]) / span : 0.0f;
			for (size_t i = 0; i < count; ++i) {
				const float a = at(prev, 1, i);
				if (channel.Interpolation == KeyframeInterpolation::Step) out[i] = a;
				else if (cubic) out[i] = Hermite(glm::vec4(a), glm::vec4(at(prev, 2, i)), glm::vec4(at(next, 0, i)), glm::vec4(at(next, 1, i)), t, span).x;
				else out[i] = glm::mix(a, at(next, 1, i), t);
			}
		}

		glm::mat4 LocalMatrix(const NodePose& pose) {
			glm::mat4 m = glm::mat4_cast(pose.Rotation);
			m[0] *= pose.Scale.x;
			m[1] *= pose.Scale.y;
			m[2] *= pose.Scale.z;
			m[3] = glm::vec4(pose.Translation, 1.0f);
			return m;
		}

		// ── Root motion ──────────────────────────────────────────────

		constexpr float k_Pi = 3.14159265358979f;
		// A clip is integrated in pieces of at most this share of its length: each piece turns less than half a turn and
		// a curved path follows its facing.
		constexpr int k_RootPiecesPerClip = 8;
		// More whole cycles than this in one step are clamped (a stalled frame must not run away).
		constexpr int k_MaxRootCycles = 64;

		glm::vec3 RotateYaw(const glm::vec3& v, float yaw) {
			const float c = std::cos(yaw);
			const float s = std::sin(yaw);
			return { c * v.x + s * v.z, v.y, -s * v.x + c * v.z };
		}

		float WrapAngle(float angle) {
			angle = std::fmod(angle + k_Pi, 2.0f * k_Pi);
			if (angle < 0.0f) angle += 2.0f * k_Pi;
			return angle - k_Pi;
		}

		// Twist of rotation about +Y (swing-twist split).
		float YawOf(const glm::quat& rotation) {
			return WrapAngle(2.0f * std::atan2(rotation.y, rotation.w));
		}

		glm::quat RotationOf(const glm::mat4& m) {
			const glm::vec3 x(m[0]), y(m[1]), z(m[2]);
			const float lx = glm::length(x), ly = glm::length(y), lz = glm::length(z);
			if (lx < 1e-12f || ly < 1e-12f || lz < 1e-12f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
			return glm::normalize(glm::quat_cast(glm::mat3(x / lx, y / ly, z / lz)));
		}

		// node and its ancestors, node first.
		void RootChain(const SkinnedMeshData& data, int node, std::vector<int>& out) {
			out.clear();
			for (int n = node; n >= 0 && static_cast<size_t>(n) < data.Nodes.size() && out.size() < data.Nodes.size(); n = data.Nodes[static_cast<size_t>(n)].Parent) {
				out.push_back(n);
			}
		}

		// Model matrix of chain[0] from the rest pose, overridden by the clip's channels at time (clip may be null).
		struct RootSampler {
			const SkinnedMeshData& Data;
			const SkeletalClip* Clip = nullptr;
			std::vector<int> Chain;
			std::vector<const SkeletalChannel*> Channels;

			RootSampler(const SkinnedMeshData& data, const SkeletalClip* clip, int node) : Data(data), Clip(clip) {
				RootChain(data, node, Chain);
				if (!clip) return;
				for (const SkeletalChannel& channel : clip->Channels) {
					if (channel.Times.empty()) continue;
					if (std::find(Chain.begin(), Chain.end(), static_cast<int>(channel.Node)) != Chain.end()) Channels.push_back(&channel);
				}
			}

			glm::mat4 Model(float time) const {
				if (Clip) time = std::clamp(time, 0.0f, std::max(Clip->Duration, 0.0f));
				glm::mat4 model(1.0f);
				for (auto it = Chain.rbegin(); it != Chain.rend(); ++it) {
					const SkeletonNode& node = Data.Nodes[static_cast<size_t>(*it)];
					NodePose local{ node.Translation, node.Rotation, node.Scale };
					for (const SkeletalChannel* channel : Channels) {
						if (static_cast<int>(channel->Node) != *it) continue;
						const glm::vec4 v = SampleChannel(*channel, time);
						switch (channel->Property) {
						case AnimatedProperty::Translation: local.Translation = glm::vec3(v); break;
						case AnimatedProperty::Rotation: local.Rotation = glm::normalize(ToQuat(v)); break;
						case AnimatedProperty::Scale: local.Scale = glm::vec3(v); break;
						}
					}
					model = model * LocalMatrix(local);
				}
				return model;
			}
		};

		// Motion between two play head times of one cycle, integrated piece by piece.
		RootMotionDelta SegmentMotion(const RootSampler& sampler, const glm::quat& restRotation, uint8_t axes, float a, float b, float duration) {
			RootMotionDelta total;
			if (a == b) return total;
			const float maxPiece = duration > 0.0f ? duration / static_cast<float>(k_RootPiecesPerClip) : std::abs(b - a);
			const int pieces = std::max(1, static_cast<int>(std::ceil(std::abs(b - a) / maxPiece - 1e-4f)));
			const glm::quat inverseRest = glm::inverse(restRotation);
			glm::mat4 previous = sampler.Model(a);
			for (int i = 1; i <= pieces; ++i) {
				const float t = i == pieces ? b : a + (b - a) * static_cast<float>(i) / static_cast<float>(pieces);
				const glm::mat4 current = sampler.Model(t);
				RootMotionDelta piece;
				glm::vec3 move = glm::vec3(current[3]) - glm::vec3(previous[3]);
				if (axes & RootMotionAxis::Yaw) {
					const float fromYaw = YawOf(RotationOf(previous) * inverseRest);
					const float toYaw = YawOf(RotationOf(current) * inverseRest);
					piece.Yaw = WrapAngle(toYaw - fromYaw);
					// In the facing at the piece's start, which the entity has taken over.
					move = RotateYaw(move, -fromYaw);
				}
				if (!(axes & RootMotionAxis::XZ)) move.x = move.z = 0.0f;
				if (!(axes & RootMotionAxis::Y)) move.y = 0.0f;
				piece.Translation = move;
				total.Append(piece);
				previous = current;
			}
			return total;
		}
	}

	void RootMotionDelta::Append(const RootMotionDelta& next) {
		Translation += RotateYaw(next.Translation, Yaw);
		Yaw += next.Yaw;
	}

	RootMotionDelta RootMotionDelta::Inverse() const {
		RootMotionDelta inverse;
		inverse.Yaw = -Yaw;
		inverse.Translation = -RotateYaw(Translation, -Yaw);
		return inverse;
	}

	RootMotionDelta RootMotionDelta::TakeShare(float share) {
		share = std::clamp(share, 0.0f, 1.0f);
		RootMotionDelta first;
		first.Translation = Translation * share;
		first.Yaw = Yaw * share;
		Translation = RotateYaw(Translation * (1.0f - share), -first.Yaw);
		Yaw -= first.Yaw;
		if (share >= 1.0f) *this = {};
		return first;
	}

	RootMotionDelta RootMotionDelta::Mix(const RootMotionDelta& a, const RootMotionDelta& b, float weightB) {
		weightB = std::clamp(weightB, 0.0f, 1.0f);
		RootMotionDelta mixed;
		mixed.Translation = glm::mix(a.Translation, b.Translation, weightB);
		mixed.Yaw = a.Yaw + (b.Yaw - a.Yaw) * weightB;
		return mixed;
	}

	int SkinnedMeshData::FindClip(std::string_view name) const {
		for (size_t i = 0; i < Clips.size(); ++i) {
			if (Clips[i].Name == name) return static_cast<int>(i);
		}
		return -1;
	}

	int SkinnedMeshData::FindNode(std::string_view name) const {
		for (size_t i = 0; i < Nodes.size(); ++i) {
			if (Nodes[i].Name == name) return static_cast<int>(i);
		}
		return -1;
	}

	namespace SkeletalAnimation {
		void RestPose(const SkinnedMeshData& data, std::vector<NodePose>& outPose) {
			outPose.resize(data.Nodes.size());
			for (size_t i = 0; i < data.Nodes.size(); ++i) {
				const SkeletonNode& node = data.Nodes[i];
				outPose[i] = { node.Translation, node.Rotation, node.Scale };
			}
		}

		void SampleClip(const SkeletalClip& clip, float time, std::vector<NodePose>& pose) {
			time = std::clamp(time, 0.0f, std::max(clip.Duration, 0.0f));
			for (const SkeletalChannel& channel : clip.Channels) {
				if (channel.Node >= pose.size() || channel.Times.empty()) continue;
				const glm::vec4 v = SampleChannel(channel, time);
				NodePose& target = pose[channel.Node];
				switch (channel.Property) {
				case AnimatedProperty::Translation: target.Translation = glm::vec3(v); break;
				case AnimatedProperty::Rotation: target.Rotation = glm::normalize(ToQuat(v)); break;
				case AnimatedProperty::Scale: target.Scale = glm::vec3(v); break;
				}
			}
		}

		void Blend(std::vector<NodePose>& pose, const std::vector<NodePose>& other, float weight) {
			weight = std::clamp(weight, 0.0f, 1.0f);
			const size_t count = std::min(pose.size(), other.size());
			for (size_t i = 0; i < count; ++i) {
				pose[i].Translation = glm::mix(pose[i].Translation, other[i].Translation, weight);
				pose[i].Rotation = ShortestSlerp(pose[i].Rotation, other[i].Rotation, weight);
				pose[i].Scale = glm::mix(pose[i].Scale, other[i].Scale, weight);
			}
		}

		void ComputeNodeMatrices(const SkinnedMeshData& data, const std::vector<NodePose>& pose, std::vector<glm::mat4>& outModel) {
			outModel.assign(data.Nodes.size(), glm::mat4(1.0f));
			for (uint32_t index : data.NodeOrder) {
				if (index >= pose.size()) continue;
				const glm::mat4 local = LocalMatrix(pose[index]);
				const int32_t parent = data.Nodes[index].Parent;
				outModel[index] = parent >= 0 ? outModel[static_cast<size_t>(parent)] * local : local;
			}
		}

		void ComputeJointMatrices(const SkinnedMeshData& data, const std::vector<glm::mat4>& nodeModel, std::vector<glm::mat4>& outJoints) {
			outJoints.resize(data.Joints.size());
			for (size_t i = 0; i < data.Joints.size(); ++i) {
				const SkinJoint& joint = data.Joints[i];
				outJoints[i] = (joint.Node < nodeModel.size() ? nodeModel[joint.Node] : glm::mat4(1.0f)) * joint.InverseBind;
			}
		}

		void AppendMorphDeltas(SkinnedMeshData& data, uint32_t firstVertex, uint32_t vertexCount, std::span<const VertexMorphDelta> deltas) {
			if (deltas.empty()) return;
			const size_t base = data.MorphDeltas.size();
			data.VertexMorphs.resize(static_cast<size_t>(firstVertex) + vertexCount);
			MorphRange* ranges = data.VertexMorphs.data() + firstVertex;
			size_t kept = 0;
			for (const VertexMorphDelta& delta : deltas) {
				if (delta.Vertex < firstVertex || delta.Vertex - firstVertex >= vertexCount) continue;
				++ranges[delta.Vertex - firstVertex].Count;
				++kept;
			}
			uint32_t next = static_cast<uint32_t>(base);
			for (uint32_t v = 0; v < vertexCount; ++v) {
				ranges[v].First = next;
				next += ranges[v].Count;
				ranges[v].Count = 0;
			}
			data.MorphDeltas.resize(base + kept);
			for (const VertexMorphDelta& delta : deltas) {
				if (delta.Vertex < firstVertex || delta.Vertex - firstVertex >= vertexCount) continue;
				MorphRange& range = ranges[delta.Vertex - firstVertex];
				data.MorphDeltas[range.First + range.Count++] = delta.Delta;
			}
		}

		void EvaluateMorphWeights(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<float>& outWeights) {
			const size_t targets = data.MorphTargets.size();
			auto rest = [&](std::vector<float>& weights) {
				weights.resize(targets);
				for (size_t i = 0; i < targets; ++i) weights[i] = data.MorphTargets[i].DefaultWeight;
			};
			rest(outWeights);
			if (targets == 0) return;
			auto validClip = [&](int clip) { return clip >= 0 && static_cast<size_t>(clip) < data.Clips.size(); };
			auto sample = [&](int index, float time, std::vector<float>& weights) {
				rest(weights);
				if (!validClip(index)) return;
				const SkeletalClip& clip = data.Clips[static_cast<size_t>(index)];
				time = std::clamp(time, 0.0f, std::max(clip.Duration, 0.0f));
				for (const MorphChannel& channel : clip.MorphChannels) SampleMorphChannel(channel, time, weights);
			};
			// Per thread: the renderer evaluates poses on worker threads.
			thread_local std::vector<float> t_Sample, t_Layer, t_Reference;
			// Weighted average into out; returns the summed weight (0 leaves the default weights).
			auto mix = [&](std::span<const SkeletalClipSample> samples, std::vector<float>& out, float fixedTime) {
				float total = 0.0f;
				for (const SkeletalClipSample& s : samples) {
					if (!validClip(s.Clip) || !(s.Weight > 0.0f)) continue;
					sample(s.Clip, fixedTime >= 0.0f ? fixedTime : s.Time, t_Sample);
					total += s.Weight;
					const float share = s.Weight / total;
					if (share >= 1.0f) out = t_Sample;
					else for (size_t i = 0; i < targets; ++i) out[i] = glm::mix(out[i], t_Sample[i], share);
				}
				if (total == 0.0f) rest(out);
				return total;
			};
			if (request.BlendCount > 0 || request.LayerCount > 0) {
				const size_t count = std::min<size_t>(request.BlendCount, SkeletalPoseRequest::k_MaxBlend);
				const float total = mix(std::span<const SkeletalClipSample>(request.Blend.data(), count), outWeights, -1.0f);
				if (total > 0.0f && total < 1.0f) {
					for (size_t i = 0; i < targets; ++i) outWeights[i] = glm::mix(data.MorphTargets[i].DefaultWeight, outWeights[i], total);
				}
				for (size_t l = 0; l < std::min<size_t>(request.LayerCount, SkeletalPoseRequest::k_MaxLayers); ++l) {
					const SkeletalLayerRequest& layer = request.Layers[l];
					const float weight = std::clamp(layer.Weight, 0.0f, 1.0f);
					const size_t samples = std::min<size_t>(layer.BlendCount, SkeletalLayerRequest::k_MaxBlend);
					if (weight <= 0.0f || samples == 0) continue;
					const std::span<const SkeletalClipSample> span(layer.Blend.data(), samples);
					t_Layer.resize(targets);
					if (mix(span, t_Layer, -1.0f) <= 0.0f) continue;
					if (layer.Additive) {
						t_Reference.resize(targets);
						mix(span, t_Reference, 0.0f);
					}
					const std::vector<uint8_t>* mask = layer.NodeMask.get();
					for (size_t i = 0; i < targets; ++i) {
						const uint32_t node = data.MorphTargets[i].Node;
						if (mask && (node >= mask->size() || (*mask)[node] == 0)) continue;
						if (layer.Additive) outWeights[i] += weight * (t_Layer[i] - t_Reference[i]);
						else outWeights[i] = glm::mix(outWeights[i], t_Layer[i], weight);
					}
				}
			}
			else {
				sample(request.Clip, request.Time, outWeights);
				if (validClip(request.PreviousClip) && request.Fade < 1.0f) {
					sample(request.PreviousClip, request.PreviousTime, t_Sample);
					const float fade = std::clamp(request.Fade, 0.0f, 1.0f);
					for (size_t i = 0; i < targets; ++i) outWeights[i] = glm::mix(t_Sample[i], outWeights[i], fade);
				}
			}
			for (const MorphWeight& set : request.MorphWeights) {
				if (set.Target < targets) outWeights[set.Target] = set.Weight;
			}
			for (float& weight : outWeights) {
				if (!std::isfinite(weight)) weight = 0.0f;
			}
		}

		void SkinVertices(const SkinnedMeshData& data, const std::vector<glm::mat4>& joints, std::vector<MeshVertex>& outVertices,
			std::span<const float> morphWeights) {
			const size_t count = data.BindVertices.size();
			outVertices.resize(count);
			const glm::mat4 identity(1.0f);
			for (size_t v = 0; v < count; ++v) {
				MeshVertex source = data.BindVertices[v];
				if (v < data.VertexMorphs.size()) {
					const MorphRange range = data.VertexMorphs[v];
					for (uint32_t i = range.First; i < range.First + range.Count; ++i) {
						const MorphDelta& delta = data.MorphDeltas[i];
						const float amount = MorphWeightOf(data, morphWeights, delta.Target);
						if (amount == 0.0f) continue;
						for (int axis = 0; axis < 3; ++axis) {
							source.Position[axis] += amount * delta.Position[axis];
							source.Normal[axis] += amount * delta.Normal[axis];
							source.Tangent[axis] += amount * delta.Tangent[axis];
						}
					}
				}
				if (v >= data.VertexJoints.size() || v >= data.VertexWeights.size()) {
					outVertices[v] = source;
					continue;
				}
				const std::array<uint16_t, 4>& influence = data.VertexJoints[v];
				const glm::vec4& weight = data.VertexWeights[v];
				glm::mat4 m(0.0f);
				for (int k = 0; k < 4; ++k) {
					if (weight[k] == 0.0f) continue;
					m += weight[k] * (influence[k] < joints.size() ? joints[influence[k]] : identity);
				}
				const glm::vec3 p = glm::vec3(m * glm::vec4(source.Position[0], source.Position[1], source.Position[2], 1.0f));
				const glm::mat3 linear(m);
				const glm::mat3 cofactor(glm::cross(linear[1], linear[2]), glm::cross(linear[2], linear[0]), glm::cross(linear[0], linear[1]));
				const float determinant = glm::dot(linear[0], cofactor[0]);
				glm::vec3 n = cofactor * glm::vec3(source.Normal[0], source.Normal[1], source.Normal[2]);
				if (determinant < 0.0f) n = -n;
				const float length = glm::length(n);
				n = length > 1e-12f ? n / length : glm::vec3(0.0f, 1.0f, 0.0f);
				MeshVertex& out = outVertices[v];
				glm::vec3 tangent = linear * glm::vec3(source.Tangent[0], source.Tangent[1], source.Tangent[2]);
				tangent -= n * glm::dot(n, tangent);
				const float tangentLength = glm::length(tangent);
				tangent = tangentLength > 1e-12f ? tangent / tangentLength : glm::vec3(0.0f);
				out.Tangent[0] = tangent.x;
				out.Tangent[1] = tangent.y;
				out.Tangent[2] = tangent.z;
				out.Tangent[3] = tangentLength > 1e-12f ? source.Tangent[3] * (determinant < 0.0f ? -1.0f : 1.0f) : 0.0f;
				out.Position[0] = p.x;
				out.Position[1] = p.y;
				out.Position[2] = p.z;
				out.Normal[0] = n.x;
				out.Normal[1] = n.y;
				out.Normal[2] = n.z;
				out.UV[0] = source.UV[0];
				out.UV[1] = source.UV[1];
			}
		}

		void ComputeJointBounds(SkinnedMeshData& data) {
			data.JointBoundsValid = !data.BindVertices.empty() && data.VertexJoints.size() >= data.BindVertices.size()
				&& data.VertexWeights.size() >= data.BindVertices.size();
			data.BoundsWeightSumMin = 1.0f;
			data.BoundsWeightSumMax = 1.0f;
			for (SkinJoint& joint : data.Joints) {
				joint.BoundsMin = glm::vec3(std::numeric_limits<float>::max());
				joint.BoundsMax = glm::vec3(std::numeric_limits<float>::lowest());
			}
			std::unordered_map<uint64_t, MorphJointBounds> morphs;
			const size_t count = std::min({ data.BindVertices.size(), data.VertexJoints.size(), data.VertexWeights.size() });
			for (size_t v = 0; v < count; ++v) {
				const MeshVertex& vertex = data.BindVertices[v];
				const glm::vec3 p(vertex.Position[0], vertex.Position[1], vertex.Position[2]);
				float sum = 0.0f;
				if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) data.JointBoundsValid = false;
				for (int k = 0; k < 4; ++k) {
					const uint16_t index = data.VertexJoints[v][k];
					const float weight = data.VertexWeights[v][k];
					sum += weight;
					if (weight == 0.0f) continue;
					if (!std::isfinite(weight) || weight < 0.0f || index >= data.Joints.size()) {
						data.JointBoundsValid = false;
						continue;
					}
					SkinJoint& joint = data.Joints[index];
					joint.BoundsMin = glm::min(joint.BoundsMin, p);
					joint.BoundsMax = glm::max(joint.BoundsMax, p);
					if (v >= data.VertexMorphs.size()) continue;
					const MorphRange range = data.VertexMorphs[v];
					for (uint32_t i = range.First; i < range.First + range.Count; ++i) {
						const MorphDelta& delta = data.MorphDeltas[i];
						const glm::vec3 d(delta.Position[0], delta.Position[1], delta.Position[2]);
						if (!std::isfinite(d.x) || !std::isfinite(d.y) || !std::isfinite(d.z)) data.JointBoundsValid = false;
						MorphJointBounds& bounds = morphs[(static_cast<uint64_t>(index) << 32) | delta.Target];
						bounds.Joint = index;
						bounds.Target = delta.Target;
						bounds.Min = glm::min(bounds.Min, d);
						bounds.Max = glm::max(bounds.Max, d);
					}
				}
				if (!std::isfinite(sum) || sum <= 0.0f) data.JointBoundsValid = false;
				data.BoundsWeightSumMin = std::min(data.BoundsWeightSumMin, sum);
				data.BoundsWeightSumMax = std::max(data.BoundsWeightSumMax, sum);
			}
			data.MorphBounds.clear();
			for (const auto& [key, bounds] : morphs) {
				if (bounds.Min != bounds.Max) data.MorphBounds.push_back(bounds);
			}
			std::sort(data.MorphBounds.begin(), data.MorphBounds.end(), [](const MorphJointBounds& a, const MorphJointBounds& b) {
				return a.Joint != b.Joint ? a.Joint < b.Joint : a.Target < b.Target;
			});
		}

		bool PosedBounds(const SkinnedMeshData& data, const std::vector<glm::mat4>& joints, glm::vec3& outMin, glm::vec3& outMax,
			std::span<const float> morphWeights) {
			if (!data.JointBoundsValid || joints.size() < data.Joints.size()) return false;
			outMin = glm::vec3(std::numeric_limits<float>::max());
			outMax = glm::vec3(std::numeric_limits<float>::lowest());
			bool any = false;
			const size_t count = std::min(data.Joints.size(), joints.size());
			size_t morph = 0;
			for (size_t i = 0; i < count; ++i) {
				const SkinJoint& joint = data.Joints[i];
				// Every target may pull its own way, so the box grows by each target's full reach.
				glm::vec3 morphMin(0.0f), morphMax(0.0f);
				for (; morph < data.MorphBounds.size() && data.MorphBounds[morph].Joint == i; ++morph) {
					const MorphJointBounds& reach = data.MorphBounds[morph];
					const float weight = MorphWeightOf(data, morphWeights, reach.Target);
					morphMin += glm::min(weight * reach.Min, weight * reach.Max);
					morphMax += glm::max(weight * reach.Min, weight * reach.Max);
				}
				if (joint.BoundsMin.x > joint.BoundsMax.x) continue;
				// Box of the transformed box: centre moves with the matrix, extent grows by |M| per axis.
				const glm::vec3 boxMin = joint.BoundsMin + morphMin;
				const glm::vec3 boxMax = joint.BoundsMax + morphMax;
				const glm::vec3 center = (boxMin + boxMax) * 0.5f;
				const glm::vec3 half = (boxMax - boxMin) * 0.5f;
				const glm::mat4& m = joints[i];
				const glm::vec3 posedCenter(m * glm::vec4(center, 1.0f));
				const glm::vec3 posedHalf = glm::abs(glm::vec3(m[0])) * half.x + glm::abs(glm::vec3(m[1])) * half.y + glm::abs(glm::vec3(m[2])) * half.z;
				for (int axis = 0; axis < 3; ++axis) {
					if (!std::isfinite(posedCenter[axis]) || !std::isfinite(posedHalf[axis])) return false;
				}
				outMin = glm::min(outMin, posedCenter - posedHalf);
				outMax = glm::max(outMax, posedCenter + posedHalf);
				any = true;
			}
			if (any) {
				const glm::vec3 minScaled = glm::min(outMin * data.BoundsWeightSumMin, outMin * data.BoundsWeightSumMax);
				const glm::vec3 maxScaled = glm::max(outMax * data.BoundsWeightSumMin, outMax * data.BoundsWeightSumMax);
				const glm::vec3 rounding = glm::max(glm::abs(minScaled), glm::abs(maxScaled)) * 1e-6f + glm::vec3(1e-6f);
				outMin = minScaled - rounding;
				outMax = maxScaled + rounding;
				for (int axis = 0; axis < 3; ++axis) {
					if (!std::isfinite(outMin[axis]) || !std::isfinite(outMax[axis])) return false;
				}
			}
			return any;
		}

		void EvaluatePose(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel) {
			std::vector<NodePose> pose, previous;
			EvaluatePose(data, request, outNodeModel, pose, previous);
		}

		void EvaluatePose(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel,
			std::vector<NodePose>& pose, std::vector<NodePose>& previous) {
			auto validClip = [&](int clip) { return clip >= 0 && static_cast<size_t>(clip) < data.Clips.size(); };
			// Weighted mix of samples into out (scratch is clobbered); returns the summed weight. fixedTime >= 0 samples
			// every clip there instead (an additive layer's reference pose).
			auto mix = [&](std::span<const SkeletalClipSample> samples, std::vector<NodePose>& out, std::vector<NodePose>& scratch,
				float fixedTime) {
				// Running weighted average: each further clip blends in by its share of the weight so far.
				float total = 0.0f;
				for (const SkeletalClipSample& sample : samples) {
					if (!validClip(sample.Clip) || !(sample.Weight > 0.0f)) continue;
					std::vector<NodePose>& target = total == 0.0f ? out : scratch;
					RestPose(data, target);
					SampleClip(data.Clips[static_cast<size_t>(sample.Clip)], fixedTime >= 0.0f ? fixedTime : sample.Time, target);
					total += sample.Weight;
					if (&target == &scratch) Blend(out, scratch, sample.Weight / total);
				}
				if (total == 0.0f) RestPose(data, out);
				return total;
			};
			// An Animator's pose: its base layer may play no model clip (rest pose) while a layer above does.
			if (request.BlendCount > 0 || request.LayerCount > 0) {
				const size_t count = std::min<size_t>(request.BlendCount, SkeletalPoseRequest::k_MaxBlend);
				const float total = mix(std::span<const SkeletalClipSample>(request.Blend.data(), count), pose, previous, -1.0f);
				if (total > 0.0f && total < 1.0f) {
					// Weights short of 1 leave the rest of the pose at the rest pose.
					RestPose(data, previous);
					Blend(previous, pose, total);
					pose.swap(previous);
				}
				const size_t layers = std::min<size_t>(request.LayerCount, SkeletalPoseRequest::k_MaxLayers);
				if (layers > 0) {
					// Per thread: the renderer evaluates poses on worker threads.
					thread_local std::vector<NodePose> t_Layer, t_Reference, t_Scratch;
					for (size_t l = 0; l < layers; ++l) {
						const SkeletalLayerRequest& layer = request.Layers[l];
						const float weight = std::clamp(layer.Weight, 0.0f, 1.0f);
						const size_t samples = std::min<size_t>(layer.BlendCount, SkeletalLayerRequest::k_MaxBlend);
						if (weight <= 0.0f || samples == 0) continue;
						const std::span<const SkeletalClipSample> span(layer.Blend.data(), samples);
						if (mix(span, t_Layer, t_Scratch, -1.0f) <= 0.0f) continue;
						if (layer.Additive) mix(span, t_Reference, t_Scratch, 0.0f);
						const std::vector<uint8_t>* mask = layer.NodeMask.get();
						for (size_t n = 0; n < pose.size() && n < t_Layer.size(); ++n) {
							if (mask && (n >= mask->size() || (*mask)[n] == 0)) continue;
							NodePose& target = pose[n];
							const NodePose& value = t_Layer[n];
							if (!layer.Additive) {
								target.Translation = glm::mix(target.Translation, value.Translation, weight);
								target.Rotation = ShortestSlerp(target.Rotation, value.Rotation, weight);
								target.Scale = glm::mix(target.Scale, value.Scale, weight);
								continue;
							}
							// The change from the clip's first frame, on top of what the layers below posed.
							const NodePose& reference = t_Reference[n];
							target.Translation += weight * (value.Translation - reference.Translation);
							const glm::quat delta = glm::normalize(glm::inverse(reference.Rotation) * value.Rotation);
							target.Rotation = glm::normalize(target.Rotation * ShortestSlerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), delta, weight));
							for (int axis = 0; axis < 3; ++axis) {
								const float ratio = std::abs(reference.Scale[axis]) > 1e-6f ? value.Scale[axis] / reference.Scale[axis] : 1.0f;
								target.Scale[axis] *= 1.0f + weight * (ratio - 1.0f);
							}
						}
					}
				}
				RemoveRootMotion(data, pose, request.RootMotionNode, request.RootMotionAxes);
				ComputeNodeMatrices(data, pose, outNodeModel);
				return;
			}
			RestPose(data, pose);
			if (validClip(request.Clip)) SampleClip(data.Clips[static_cast<size_t>(request.Clip)], request.Time, pose);
			if (validClip(request.PreviousClip) && request.Fade < 1.0f) {
				RestPose(data, previous);
				SampleClip(data.Clips[static_cast<size_t>(request.PreviousClip)], request.PreviousTime, previous);
				Blend(previous, pose, request.Fade);
				pose.swap(previous);
			}
			RemoveRootMotion(data, pose, request.RootMotionNode, request.RootMotionAxes);
			ComputeNodeMatrices(data, pose, outNodeModel);
		}

		namespace {
			struct StoredPose {
				std::weak_ptr<const SkinnedMeshData> Data;
				SkeletalPoseRequest Request;
				std::vector<glm::mat4> Nodes;
			};
			// Direct-mapped: a pose that falls on a used slot replaces it.
			struct PoseStore {
				std::mutex Mutex;
				std::array<StoredPose, 256> Slots;

				StoredPose& SlotOf(const SkinnedMeshData* data, const SkeletalPoseRequest& request) {
					size_t hash = std::hash<const void*>{}(data);
					auto add = [&](size_t value) { hash = (hash ^ (hash >> 15) ^ value) * 0x9e3779b1u; };
					// Some standard libraries hash floats by their raw bits. Mix the exponent and
					// mantissa into the slot index even when only the last blend weight changes.
					auto addFloat = [&](float value) {
						const uint32_t bits = value == 0.0f ? 0u : std::bit_cast<uint32_t>(value);
						add(std::rotl(bits * 0x9e3779b1u, 8));
					};
					auto addSample = [&](int clip, float time, float weight) {
						add(static_cast<size_t>(clip));
						addFloat(time);
						addFloat(weight);
					};
					addSample(request.Clip, request.Time, request.Fade);
					for (size_t i = 0; i < std::min<size_t>(request.BlendCount, request.Blend.size()); ++i) {
						addSample(request.Blend[i].Clip, request.Blend[i].Time, request.Blend[i].Weight);
					}
					for (size_t l = 0; l < std::min<size_t>(request.LayerCount, request.Layers.size()); ++l) {
						const SkeletalLayerRequest& layer = request.Layers[l];
						add(std::hash<const void*>{}(layer.NodeMask.get()));
						addFloat(layer.Weight);
						// All of them: a crowd in step often differs only in how one layer is mixed.
						for (size_t i = 0; i < std::min<size_t>(layer.BlendCount, layer.Blend.size()); ++i) {
							addSample(layer.Blend[i].Clip, layer.Blend[i].Time, layer.Blend[i].Weight);
						}
					}
					return Slots[hash % Slots.size()];
				}

				const StoredPose* Find(const std::shared_ptr<const SkinnedMeshData>& data, const SkeletalPoseRequest& request) {
					const StoredPose& slot = SlotOf(data.get(), request);
					return slot.Request == request && slot.Data.lock() == data ? &slot : nullptr;
				}
			};
			PoseStore& Poses() {
				static PoseStore s_Poses;
				return s_Poses;
			}
		}

		bool FindNodeMatrices(const std::shared_ptr<const SkinnedMeshData>& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel) {
			if (!data) return false;
			PoseStore& poses = Poses();
			const std::scoped_lock lock(poses.Mutex);
			const StoredPose* stored = poses.Find(data, request);
			if (stored) outNodeModel = stored->Nodes;
			return stored != nullptr;
		}

		bool FindNodeMatrix(const std::shared_ptr<const SkinnedMeshData>& data, const SkeletalPoseRequest& request, size_t node, glm::mat4& outModel) {
			if (!data) return false;
			PoseStore& poses = Poses();
			const std::scoped_lock lock(poses.Mutex);
			const StoredPose* stored = poses.Find(data, request);
			if (!stored || node >= stored->Nodes.size()) return false;
			outModel = stored->Nodes[node];
			return true;
		}

		void StoreNodeMatrices(const std::shared_ptr<const SkinnedMeshData>& data, const SkeletalPoseRequest& request, const std::vector<glm::mat4>& nodeModel) {
			if (!data) return;
			PoseStore& poses = Poses();
			const std::scoped_lock lock(poses.Mutex);
			StoredPose& slot = poses.SlotOf(data.get(), request);
			slot.Data = data;
			slot.Request = request;
			slot.Nodes = nodeModel;
		}

		bool AdvanceTime(float& time, float delta, float duration, bool loop) {
			if (duration <= 0.0f) {
				time = 0.0f;
				return loop;
			}
			time += delta;
			if (loop) {
				time = std::fmod(time, duration);
				if (time < 0.0f) time += duration;
				return true;
			}
			if (time >= duration) {
				time = duration;
				return delta <= 0.0f;
			}
			if (time <= 0.0f) {
				time = 0.0f;
				return delta >= 0.0f;
			}
			return true;
		}

		int ResolveRootMotionNode(const SkinnedMeshData& data, std::string_view bone) {
			if (!bone.empty()) return data.FindNode(bone);
			auto depthOf = [&](uint32_t node) {
				int depth = 0;
				for (int32_t n = data.Nodes[node].Parent; n >= 0 && depth <= static_cast<int>(data.Nodes.size()); n = data.Nodes[static_cast<size_t>(n)].Parent) ++depth;
				return depth;
			};
			int best = -1;
			int bestDepth = std::numeric_limits<int>::max();
			for (const SkinJoint& joint : data.Joints) {
				if (joint.Node >= data.Nodes.size()) continue;
				const int depth = depthOf(joint.Node);
				if (depth < bestDepth) {
					best = static_cast<int>(joint.Node);
					bestDepth = depth;
				}
			}
			if (best >= 0) return best;
			// Node animation without a skin: the topmost node a clip translates or turns.
			for (uint32_t node : data.NodeOrder) {
				for (const SkeletalClip& clip : data.Clips) {
					for (const SkeletalChannel& channel : clip.Channels) {
						if (channel.Node == node && channel.Property != AnimatedProperty::Scale) return static_cast<int>(node);
					}
				}
			}
			return -1;
		}

		RootMotionDelta ClipRootMotion(const SkinnedMeshData& data, int clip, int node, uint8_t axes, float from, float to, bool loop) {
			if (clip < 0 || static_cast<size_t>(clip) >= data.Clips.size() || node < 0 || static_cast<size_t>(node) >= data.Nodes.size()
				|| axes == 0 || !(from != to) || !std::isfinite(from) || !std::isfinite(to)) {
				return {};
			}
			if (to < from) return ClipRootMotion(data, clip, node, axes, to, from, loop).Inverse();
			const SkeletalClip& source = data.Clips[static_cast<size_t>(clip)];
			const float duration = source.Duration;
			if (!(duration > 0.0f)) return {};
			const RootSampler sampler(data, &source, node);
			const glm::quat restRotation = RotationOf(RootSampler(data, nullptr, node).Model(0.0f));
			if (!loop) {
				return SegmentMotion(sampler, restRotation, axes, std::clamp(from, 0.0f, duration), std::clamp(to, 0.0f, duration), duration);
			}

			const double firstCycle = std::floor(static_cast<double>(from) / duration);
			const double lastCycle = std::floor(static_cast<double>(to) / duration);
			const float a = static_cast<float>(from - firstCycle * duration);
			const float b = static_cast<float>(to - lastCycle * duration);
			if (firstCycle == lastCycle) return SegmentMotion(sampler, restRotation, axes, a, b, duration);
			// To the clip's end, whole cycles, then on from its start: the end and start poses are never subtracted.
			RootMotionDelta total = SegmentMotion(sampler, restRotation, axes, a, duration, duration);
			const int cycles = static_cast<int>(std::min(lastCycle - firstCycle - 1.0, static_cast<double>(k_MaxRootCycles)));
			if (cycles > 0) {
				const RootMotionDelta cycle = SegmentMotion(sampler, restRotation, axes, 0.0f, duration, duration);
				for (int i = 0; i < cycles; ++i) total.Append(cycle);
			}
			total.Append(SegmentMotion(sampler, restRotation, axes, 0.0f, b, duration));
			return total;
		}

		void RemoveRootMotion(const SkinnedMeshData& data, std::vector<NodePose>& pose, int node, uint8_t axes) {
			if (node < 0 || static_cast<size_t>(node) >= pose.size() || static_cast<size_t>(node) >= data.Nodes.size() || axes == 0) return;
			thread_local std::vector<int> t_Chain;
			RootChain(data, node, t_Chain);
			glm::mat4 parent(1.0f);
			glm::mat4 rest(1.0f);
			for (auto it = t_Chain.rbegin(); it != t_Chain.rend(); ++it) {
				const size_t n = static_cast<size_t>(*it);
				const SkeletonNode& restNode = data.Nodes[n];
				rest = rest * LocalMatrix({ restNode.Translation, restNode.Rotation, restNode.Scale });
				if (*it != node) parent = parent * (n < pose.size() ? LocalMatrix(pose[n]) : glm::mat4(1.0f));
			}
			NodePose& local = pose[static_cast<size_t>(node)];
			const glm::mat4 model = parent * LocalMatrix(local);
			glm::mat3 basis(model);
			glm::vec3 position(model[3]);
			const glm::vec3 restPosition(rest[3]);
			if (axes & RootMotionAxis::Yaw) {
				const float yaw = YawOf(RotationOf(model) * glm::inverse(RotationOf(rest)));
				basis = glm::mat3_cast(glm::angleAxis(-yaw, glm::vec3(0.0f, 1.0f, 0.0f))) * basis;
			}
			if (axes & RootMotionAxis::XZ) {
				position.x = restPosition.x;
				position.z = restPosition.z;
			}
			if (axes & RootMotionAxis::Y) position.y = restPosition.y;
			glm::mat4 extracted(basis);
			extracted[3] = glm::vec4(position, 1.0f);
			const glm::mat4 result = glm::inverse(parent) * extracted;
			local.Translation = glm::vec3(result[3]);
			local.Rotation = RotationOf(result);
		}
	}

}
