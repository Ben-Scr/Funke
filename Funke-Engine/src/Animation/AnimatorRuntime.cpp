#include "pch.hpp"
#include "Animation/AnimatorRuntime.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/NameComponent.hpp"
#if FUNKE_WITH_3D
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#endif
#include "Core/Application.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/InspectorEventDispatch.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>

namespace Funke {
	namespace {
		// Keeps a motion with a zero or negative Speed from stalling or reversing the shared clock.
		constexpr float k_MinMotionSpeed = 0.01f;
		constexpr uint8_t k_TargetRead = 1;
		constexpr uint8_t k_TargetChanged = 2;

		const std::string* DiscreteValueAt(const AnimationTrack& track, float time) {
			const auto& keys = track.DiscreteKeys;
			if (keys.empty()) return nullptr;
			const auto next = std::upper_bound(keys.begin(), keys.end(), time,
				[](float t, const DiscreteKeyframe& key) { return t < key.Time; });
			return next == keys.begin() ? &keys.front().Value : &(next - 1)->Value;
		}

		bool StateLoops(const AnimatorState& state, const AnimationClip* clip) {
			switch (state.Loop) {
			case AnimatorStateLoop::Loop: return true;
			case AnimatorStateLoop::Once: return false;
			case AnimatorStateLoop::FromClip:
			default: return clip ? clip->Loop : true;
			}
		}

		uint64_t SlotClipGuid(const AnimatorState& state, uint32_t motion) {
			if (!state.UsesBlendTree) return state.Clip;
			return motion < state.BlendTree.Motions.size() ? state.BlendTree.Motions[motion].Clip : 0;
		}

		const std::string& SlotModelClipName(const AnimatorState& state, uint32_t motion) {
			static const std::string s_None;
			if (!state.UsesBlendTree) return state.ModelClip;
			return motion < state.BlendTree.Motions.size() ? state.BlendTree.Motions[motion].ModelClip : s_None;
		}

		bool IsSelfOrDescendant(Scene& scene, EntityHandle entity, EntityHandle ancestor) {
			if (!scene.GetRegistry().valid(entity)) return false;
			for (Entity current = scene.GetEntity(entity); current.IsValid(); current = current.GetParent()) {
				if (current.GetHandle() == ancestor) return true;
			}
			return false;
		}

#if FUNKE_WITH_3D
		// Depth first; a child with an Animator of its own owns the rigs below it.
		EntityHandle FindRig(Scene& scene, EntityHandle entity, bool isOwner) {
			auto& registry = scene.GetRegistry();
			if (!registry.valid(entity)) return entt::null;
			if (!isOwner && registry.all_of<AnimatorComponent>(entity)) return entt::null;
			if (registry.all_of<SkinnedMeshRendererComponent>(entity)) return entity;
			const std::span<const EntityHandle> children = scene.GetEntity(entity).GetChildren();
			for (EntityHandle child : children) {
				if (const EntityHandle rig = FindRig(scene, child, false); rig != entt::null) return rig;
			}
			return entt::null;
		}
#endif

		// "Layer 'Upper Body': " for messages about extra layers, nothing for the base layer.
		std::string LayerPrefix(const AnimatorLayer* settings) {
			return settings ? "Layer '" + settings->Name + "': " : std::string{};
		}
	}

	AnimatorRuntime& AnimatorRuntimeHandle::GetOrCreate() {
		if (!m_Runtime) m_Runtime = std::make_shared<AnimatorRuntime>();
		return *m_Runtime;
	}

	// ── Layers and clip slots ────────────────────────────────────────

	void AnimatorRuntime::RebuildLayers(const AnimatorController* previous) {
		std::vector<Layer> old = std::move(m_Layers);
		m_Layers.clear();
		if (!m_Controller) {
			RebuildSlots();
			return;
		}
		const size_t extra = std::min<size_t>(m_Controller->Layers.size(), k_MaxAnimatorLayers);
		m_Layers.resize(extra + 1);
		m_Layers[0].Graph = m_Controller.get();
		for (size_t i = 1; i <= extra; ++i) {
			const AnimatorLayer& settings = m_Controller->Layers[i - 1];
			Layer& layer = m_Layers[i];
			layer.Graph = &settings;
			layer.Settings = &settings;
			// A hot reload keeps each layer's current state, found by the layer's name.
			for (Layer& before : old) {
				if (!previous || !before.Settings || !before.OwnedMachine || before.Settings->Name != settings.Name) continue;
				layer.OwnedMachine = std::move(before.OwnedMachine);
				layer.OwnedMachine->RebindLayer(*before.Graph, settings, &m_Machine);
				break;
			}
			if (!layer.OwnedMachine) {
				layer.OwnedMachine = std::make_unique<AnimatorStateMachine>();
				layer.OwnedMachine->ResetLayer(settings, &m_Machine);
			}
		}
		for (Layer& layer : m_Layers) layer.Transitions.Build(*layer.Graph);
		RebuildSlots();
		BuildNodeMasks();
	}

	void AnimatorRuntime::RebuildSlots() {
		m_ClipsResolved = false;
		m_HasStates = false;
		m_HasBlendTrees = false;
		m_HasModelClips = false;
		uint32_t total = 0;
		for (Layer& layer : m_Layers) {
			m_HasStates |= !layer.Graph->States.empty();
			layer.Slots.clear();
			layer.Slots.reserve(layer.Graph->States.size());
			for (const AnimatorState& state : layer.Graph->States) {
				const uint32_t count = state.UsesBlendTree ? static_cast<uint32_t>(state.BlendTree.Motions.size()) : 1u;
				layer.Slots.push_back({ total, count });
				total += count;
				m_HasBlendTrees = m_HasBlendTrees || state.UsesBlendTree;
				m_HasModelClips = m_HasModelClips || state.UsesModelClips();
			}
			layer.Infos.assign(layer.Graph->States.size(), {});
		}
		m_SlotClips.assign(total, nullptr);
		m_SlotUsable.assign(total, 0);
		m_SlotWeights.assign(total, 0.0f);
		m_SlotLength.assign(total, 0.0f);
		m_SlotModelName.assign(total, std::string{});
		m_SlotModelClip.assign(total, -1);
		for (Layer& layer : m_Layers) {
			for (size_t i = 0; i < layer.Graph->States.size(); ++i) {
				for (uint32_t m = 0; m < layer.Slots[i].Count; ++m) {
					m_SlotModelName[layer.Slots[i].Begin + m] = SlotModelClipName(layer.Graph->States[i], m);
				}
			}
		}
		ResolveModelSlots();
		m_BindingsDirty = true;
	}

	void AnimatorRuntime::ResolveModelSlots() {
		for (size_t slot = 0; slot < m_SlotModelName.size(); ++slot) {
			if (m_SlotModelName[slot].empty()) continue;
			int clip = -1;
			float length = 0.0f;
#if FUNKE_WITH_3D
			if (m_RigData) {
				clip = m_RigData->FindClip(m_SlotModelName[slot]);
				if (clip >= 0) length = std::max(m_RigData->Clips[static_cast<size_t>(clip)].Duration, 0.0f);
			}
#endif
			m_SlotModelClip[slot] = clip;
			m_SlotUsable[slot] = clip >= 0 ? 1 : 0;
			m_SlotLength[slot] = length;
		}
	}

	void AnimatorRuntime::BuildNodeMasks() {
		for (Layer& layer : m_Layers) {
			layer.NodeMask.reset();
#if FUNKE_WITH_3D
			if (!layer.Settings || layer.Settings->Mask.Bones.empty() || !m_RigData) continue;
			const SkinnedMeshData& data = *m_RigData;
			auto mask = std::make_shared<std::vector<uint8_t>>(data.Nodes.size(), 0);
			for (const std::string& bone : layer.Settings->Mask.Bones) {
				if (const int node = data.FindNode(bone); node >= 0) (*mask)[static_cast<size_t>(node)] = 1;
			}
			// Parents come first, so a listed bone passes itself on to everything below it.
			for (uint32_t node : data.NodeOrder) {
				const int32_t parent = node < data.Nodes.size() ? data.Nodes[node].Parent : -1;
				if (parent >= 0 && (*mask)[static_cast<size_t>(parent)]) (*mask)[node] = 1;
			}
			layer.NodeMask = std::move(mask);
#endif
		}
	}

	void AnimatorRuntime::UpdateClipInfos() {
		for (Layer& layer : m_Layers) {
			const size_t stateCount = std::min(layer.Graph->States.size(), layer.Slots.size());
			layer.Infos.resize(layer.Graph->States.size());
			for (size_t i = 0; i < stateCount; ++i) {
				const AnimatorState& state = layer.Graph->States[i];
				const StateSlots slots = layer.Slots[i];
				int firstUsable = -1;
				for (uint32_t m = 0; m < slots.Count; ++m) {
					if (m_SlotUsable[slots.Begin + m]) { firstUsable = static_cast<int>(slots.Begin + m); break; }
				}
				AnimatorStateClipInfo& info = layer.Infos[i];
				if (state.Loop == AnimatorStateLoop::FromClip && firstUsable >= 0 && !m_SlotModelName[static_cast<size_t>(firstUsable)].empty()) {
					// Model clips have no loop flag of their own; the renderer's Loop stands in.
					info.Loop = m_RigLoop;
				}
				else {
					info.Loop = StateLoops(state, firstUsable >= 0 ? m_SlotClips[static_cast<size_t>(firstUsable)].get() : nullptr);
				}
				if (state.UsesBlendTree) {
					// Normalized time: the machine's clock counts cycles, RefreshBlendTrees sets how fast.
					info.Length = firstUsable >= 0 ? 1.0f : 0.0f;
				}
				else {
					info.Length = slots.Count > 0 && m_SlotUsable[slots.Begin] ? m_SlotLength[slots.Begin] : 0.0f;
					info.TimeScale = 1.0f;
				}
			}
		}
	}

	bool AnimatorRuntime::Sync(const AnimatorComponent& component) {
		if (!component.Controller && component.Clip && !m_ControllerGuid && m_ClipGuid == component.Clip
			&& m_ClipsResolved && m_ClipRevision == AnimationClipLibrary::GetRevision()) return m_HasStates;
		std::shared_ptr<const AnimatorController> controller;
		if (component.Controller != 0) {
			controller = AnimatorControllerLibrary::Get(component.Controller);
		}
		else if (component.Clip != 0) {
			// A lone clip plays as a one-state controller, so both paths share playback and events.
			if (!m_Controller || m_ControllerGuid != 0 || m_ClipGuid != component.Clip) {
				AnimatorController single;
				AnimatorState state;
				state.Name = "Default";
				state.Clip = component.Clip;
				single.States.push_back(state);
				controller = std::make_shared<const AnimatorController>(std::move(single));
			}
			else {
				controller = m_Controller;
			}
		}

		if (controller != m_Controller) {
			// Kept alive until the layers have been rebound against it.
			const std::shared_ptr<const AnimatorController> previous = m_Controller;
			const bool rebind = previous && controller && m_ControllerGuid == component.Controller && m_ClipGuid == component.Clip;
			if (rebind) m_Machine.Rebind(*previous, *controller);
			else if (controller) m_Machine.Reset(*controller);
			m_Controller = controller;
			m_ControllerGuid = component.Controller;
			m_ClipGuid = component.Clip;
			RebuildLayers(rebind ? previous.get() : nullptr);
		}
		if (!m_Controller) {
			m_Layers.clear();
			m_SlotClips.clear();
			return false;
		}
		if (m_Layers.empty()) RebuildLayers(nullptr);

		// The controller and resolved clips are immutable. Failed loads still use the library's retry timer.
		const uint64_t revision = AnimationClipLibrary::GetRevision();
		if (m_ClipsResolved && revision == m_ClipRevision) return m_HasStates;
		bool resolved = true;
		for (Layer& layer : m_Layers) {
			for (size_t i = 0; i < layer.Graph->States.size() && i < layer.Slots.size(); ++i) {
				const AnimatorState& state = layer.Graph->States[i];
				const StateSlots slots = layer.Slots[i];
				for (uint32_t m = 0; m < slots.Count; ++m) {
					const size_t slot = slots.Begin + m;
					// Model clip slots are resolved against the rig by SyncRig.
					if (!m_SlotModelName[slot].empty()) continue;
					const uint64_t guid = SlotClipGuid(state, m);
					std::shared_ptr<const AnimationClip> clip = AnimationClipLibrary::Get(guid);
					if (guid && !clip) resolved = false;
					if (clip != m_SlotClips[slot]) {
						m_SlotClips[slot] = std::move(clip);
						m_BindingsDirty = true;
					}
					const AnimationClip* loaded = m_SlotClips[slot].get();
					m_SlotUsable[slot] = loaded ? 1 : 0;
					m_SlotLength[slot] = loaded ? loaded->Length : 0.0f;
				}
			}
		}
		UpdateClipInfos();
		m_ClipRevision = revision;
		m_ClipsResolved = resolved;
		return m_HasStates;
	}

	// ── Per-frame values ─────────────────────────────────────────────

	bool AnimatorRuntime::IsBlendTree(const Layer& layer, int state) const {
		return state >= 0 && state < static_cast<int>(layer.Graph->States.size()) && layer.Graph->States[static_cast<size_t>(state)].UsesBlendTree;
	}

	void AnimatorRuntime::RefreshLayerWeights() {
		for (Layer& layer : m_Layers) {
			if (!layer.Settings) {
				layer.Weight = 1.0f;
				continue;
			}
			float weight = layer.Settings->Weight;
			if (!layer.Settings->WeightParameter.empty()) {
				const int p = m_Controller->FindParameter(layer.Settings->WeightParameter);
				if (p >= 0 && m_Controller->Parameters[static_cast<size_t>(p)].Type == AnimatorParameterType::Float) {
					weight = m_Machine.GetFloat(layer.Settings->WeightParameter);
				}
			}
			layer.Weight = std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f;
		}
	}

	void AnimatorRuntime::RefreshBlendTrees() {
		if (!m_Controller) return;
		for (Layer& layer : m_Layers) {
			for (size_t i = 0; i < layer.Graph->States.size() && i < layer.Slots.size(); ++i) {
				const AnimatorState& state = layer.Graph->States[i];
				if (!state.UsesBlendTree) continue;
				const StateSlots slots = layer.Slots[i];
				if (slots.Begin + slots.Count > m_SlotWeights.size()) continue;

				float value = 0.0f;
				if (const int p = m_Controller->FindParameter(state.BlendTree.Parameter); p >= 0) {
					const AnimatorParameterType type = m_Controller->Parameters[static_cast<size_t>(p)].Type;
					if (type == AnimatorParameterType::Float) value = m_Machine.GetFloat(state.BlendTree.Parameter);
					else if (type == AnimatorParameterType::Int) value = static_cast<float>(m_Machine.GetInt(state.BlendTree.Parameter));
				}
				const std::span<float> weights(m_SlotWeights.data() + slots.Begin, slots.Count);
				ComputeBlendTree1DWeights(state.BlendTree.Motions, value,
					std::span<const uint8_t>(m_SlotUsable.data() + slots.Begin, slots.Count), weights);

				// One cycle lasts the weighted mix of the motions' lengths, so a walk/run blend keeps the feet in step.
				float length = 0.0f;
				for (uint32_t m = 0; m < slots.Count; ++m) {
					if (!m_SlotUsable[slots.Begin + m] || weights[m] <= 0.0f) continue;
					length += weights[m] * m_SlotLength[slots.Begin + m] / std::max(state.BlendTree.Motions[m].Speed, k_MinMotionSpeed);
				}
				layer.Infos[i].TimeScale = length > 0.0f ? 1.0f / length : 1.0f;
			}
		}
	}

	int AnimatorRuntime::DominantSlot(const Layer& layer, int state) const {
		if (state < 0 || state >= static_cast<int>(layer.Slots.size())) return -1;
		const StateSlots slots = layer.Slots[static_cast<size_t>(state)];
		if (!IsBlendTree(layer, state)) return slots.Count > 0 ? static_cast<int>(slots.Begin) : -1;
		int best = -1;
		float bestWeight = 0.0f;
		for (uint32_t m = 0; m < slots.Count; ++m) {
			const size_t slot = slots.Begin + m;
			// Strictly greater: the first listed motion wins a tie.
			if (m_SlotWeights[slot] > bestWeight) {
				bestWeight = m_SlotWeights[slot];
				best = static_cast<int>(slot);
			}
		}
		return best;
	}

	void AnimatorRuntime::ExpandSamples(const Layer& layer, const std::vector<AnimatorPlaybackSample>& states, std::vector<SlotSample>& out) const {
		out.clear();
		for (const AnimatorPlaybackSample& sample : states) {
			if (sample.State < 0 || sample.State >= static_cast<int>(layer.Slots.size()) || sample.Weight <= 0.0f) continue;
			const StateSlots slots = layer.Slots[static_cast<size_t>(sample.State)];
			if (!IsBlendTree(layer, sample.State)) {
				if (slots.Count > 0) out.push_back({ static_cast<int>(slots.Begin), sample.ClipTime, sample.Weight });
				continue;
			}
			// sample.ClipTime is the tree's normalized time; every motion plays the same fraction of its own clip.
			for (uint32_t m = 0; m < slots.Count; ++m) {
				const size_t slot = slots.Begin + m;
				const float weight = m_SlotWeights[slot];
				if (weight <= 0.0f || !m_SlotUsable[slot]) continue;
				const float length = std::max(m_SlotLength[slot], 0.0f);
				out.push_back({ static_cast<int>(slot), std::clamp(sample.ClipTime * length, 0.0f, length), sample.Weight * weight });
			}
		}
	}

	// ── Rig ──────────────────────────────────────────────────────────

	void AnimatorRuntime::SyncRig(Scene& scene, Entity owner) {
#if FUNKE_WITH_3D
		auto& registry = scene.GetRegistry();
		const EntityHandle self = owner.GetHandle();
		auto release = [&](EntityHandle rig) {
			if (rig == entt::null || !registry.valid(rig)) return;
			if (auto* renderer = registry.try_get<SkinnedMeshRendererComponent>(rig); renderer && renderer->DrivenBy == self) {
				renderer->DrivenBy = entt::null;
				renderer->AnimatorPoseValid = false;
				renderer->Awoken = false;
			}
		};

		EntityHandle rig = entt::null;
		if (m_HasModelClips) {
			rig = m_Rig;
			if (rig == entt::null || !registry.valid(rig) || !registry.all_of<SkinnedMeshRendererComponent>(rig)
				|| !IsSelfOrDescendant(scene, rig, self)) {
				rig = FindRig(scene, self, true);
			}
		}
		if (rig != m_Rig) {
			release(m_Rig);
			m_Rig = rig;
			m_BindingsDirty = true;
		}

		std::shared_ptr<const SkinnedMeshData> data;
		bool loop = m_RigLoop;
		if (rig != entt::null) {
			const SkinnedMeshRendererComponent& renderer = registry.get<SkinnedMeshRendererComponent>(rig);
			if (const MeshAsset* asset = MeshLibrary::Get(renderer.Model)) data = asset->Skin;
			loop = renderer.Loop;
			if (data != m_RigData) {
				const std::string path = AssetRegistry::ResolvePath(renderer.Model);
				m_RigModelName = path.empty() ? std::to_string(renderer.Model) : std::filesystem::path(path).filename().string();
			}
		}
		if (data != m_RigData || loop != m_RigLoop) {
			const bool dataChanged = data != m_RigData;
			m_RigData = std::move(data);
			m_RigLoop = loop;
			ResolveModelSlots();
			UpdateClipInfos();
			if (dataChanged) BuildNodeMasks();
			m_BindingsDirty = true;
		}
#else
		(void)scene;
		(void)owner;
#endif
	}

	std::vector<std::string> AnimatorRuntime::GetRigClipNames() const {
		std::vector<std::string> names;
#if FUNKE_WITH_3D
		if (m_RigData) {
			for (const SkeletalClip& clip : m_RigData->Clips) names.push_back(clip.Name);
		}
#endif
		return names;
	}

	void AnimatorRuntime::WriteRigPose(Scene& scene, Entity owner) {
#if FUNKE_WITH_3D
		if (!m_HasModelClips || m_Rig == entt::null) return;
		auto* renderer = scene.GetRegistry().try_get<SkinnedMeshRendererComponent>(m_Rig);
		if (!renderer) return;
		renderer->DrivenBy = owner.GetHandle();

		// A layer's model clips, the heaviest k_MaxBlend of them, weights normalized; false when none plays.
		auto collect = [&](const std::vector<SlotSample>& samples, std::array<SkeletalClipSample, SkeletalPoseRequest::k_MaxBlend>& out,
			uint8_t& count) {
			m_RigSamples.clear();
			float total = 0.0f;
			for (const SlotSample& sample : samples) {
				if (sample.Slot < 0 || sample.Slot >= static_cast<int>(m_SlotModelClip.size()) || !(sample.Weight > 0.0f)) continue;
				const int clip = m_SlotModelClip[static_cast<size_t>(sample.Slot)];
				if (clip < 0) continue;
				m_RigSamples.push_back({ sample.Slot, clip, sample.ClipTime, sample.Weight });
				total += sample.Weight;
			}
			if (total <= 0.0f) return false;
			if (m_RigSamples.size() > out.size()) {
				// The heaviest clips; ties by slot so the pose doesn't flicker between equal weights.
				std::partial_sort(m_RigSamples.begin(), m_RigSamples.begin() + static_cast<std::ptrdiff_t>(out.size()), m_RigSamples.end(),
					[](const RigSample& a, const RigSample& b) { return a.Weight != b.Weight ? a.Weight > b.Weight : a.Slot < b.Slot; });
				m_RigSamples.resize(out.size());
				total = 0.0f;
				for (const RigSample& sample : m_RigSamples) total += sample.Weight;
			}
			out = {};
			count = static_cast<uint8_t>(m_RigSamples.size());
			for (size_t i = 0; i < m_RigSamples.size(); ++i) {
				// Normalized: states without model clips don't pull the rig towards its rest pose.
				out[i] = { m_RigSamples[i].Clip, m_RigSamples[i].Time, m_RigSamples[i].Weight / total };
			}
			return true;
		};

		// The base layer keeps its last pose while it plays no model clip, like unanimated properties.
		SkeletalPoseRequest request = renderer->AnimatorPoseValid ? renderer->AnimatorPose : SkeletalPoseRequest{};
		bool any = !m_Layers.empty() && collect(m_Layers[0].SlotSamples, request.Blend, request.BlendCount);
		request.LayerCount = 0;
		request.Layers = {};
		for (size_t l = 1; l < m_Layers.size() && request.LayerCount < SkeletalPoseRequest::k_MaxLayers; ++l) {
			const Layer& layer = m_Layers[l];
			if (layer.Weight <= 0.0f) continue;
			SkeletalLayerRequest layerRequest;
			if (!collect(layer.SlotSamples, layerRequest.Blend, layerRequest.BlendCount)) continue;
			layerRequest.Weight = layer.Weight;
			layerRequest.Additive = layer.Settings && layer.Settings->Blending == AnimatorLayerBlending::Additive;
			layerRequest.NodeMask = layer.NodeMask;
			request.Layers[request.LayerCount++] = std::move(layerRequest);
			any = true;
		}
		if (!any && !renderer->AnimatorPoseValid) return;
		renderer->AnimatorPose = std::move(request);
		renderer->AnimatorPoseValid = true;
#else
		(void)scene;
		(void)owner;
#endif
	}

	void AnimatorRuntime::QueueRootMotion(Scene& scene, float nextFadeBefore, float seconds) {
#if FUNKE_WITH_3D
		if (!m_HasModelClips || m_Rig == entt::null || !m_RigData || m_Layers.empty()) return;
		auto* renderer = scene.GetRegistry().try_get<SkinnedMeshRendererComponent>(m_Rig);
		if (!renderer || !renderer->DeliversRootMotion()) return;
		const SkinnedMeshData& data = *m_RigData;
		const int node = SkeletalAnimation::ResolveRootMotionNode(data, renderer->RootMotionBone);
		const uint8_t axes = renderer->GetRootMotionAxes();
		const Layer& base = m_Layers[0];
		const AnimatorStateMachine& machine = MachineOf(base);
		// The windows hold the unwrapped state time each state covered, so loops add cycles instead of jumping back and
		// a Play / CrossFade from script (a jump of the play head) adds nothing.
		const std::vector<AnimatorPlaybackWindow>& windows = machine.GetLastWindows();
		// The crossfade target's weight over this step (it may have finished during it).
		const float nextFadeAfter = machine.IsInTransition() ? machine.GetTransitionProgress() : 1.0f;
		const float nextWeight = 0.5f * (nextFadeBefore + nextFadeAfter);
		RootMotionDelta total;
		float totalWeight = 0.0f;
		for (size_t w = 0; w < windows.size(); ++w) {
			const float windowWeight = windows.size() == 1 ? 1.0f : (w == 0 ? 1.0f - nextWeight : nextWeight);
			const int state = windows[w].State;
			if (!(windowWeight > 0.0f) || state < 0 || static_cast<size_t>(state) >= base.Slots.size() || static_cast<size_t>(state) >= base.Infos.size()) continue;
			const StateSlots slots = base.Slots[static_cast<size_t>(state)];
			const bool blendTree = IsBlendTree(base, state);
			const uint32_t count = blendTree ? slots.Count : std::min<uint32_t>(slots.Count, 1u);
			for (uint32_t m = 0; m < count; ++m) {
				const size_t slot = slots.Begin + m;
				if (slot >= m_SlotModelClip.size() || m_SlotModelClip[slot] < 0) continue;
				const float weight = windowWeight * (blendTree ? m_SlotWeights[slot] : 1.0f);
				if (!(weight > 0.0f)) continue;
				// A blend tree's clock is normalized: each motion plays the same fraction of its own clip.
				const float scale = blendTree ? std::max(m_SlotLength[slot], 0.0f) : 1.0f;
				const RootMotionDelta motion = SkeletalAnimation::ClipRootMotion(data, m_SlotModelClip[slot], node, axes,
					windows[w].From * scale, windows[w].To * scale, base.Infos[static_cast<size_t>(state)].Loop);
				total.Translation += weight * motion.Translation;
				total.Yaw += weight * motion.Yaw;
				totalWeight += weight;
			}
		}
		// Normalized like the rig pose: states without model clips don't slow the motion down.
		if (totalWeight > 0.0f) {
			total.Translation /= totalWeight;
			total.Yaw /= totalWeight;
			renderer->PendingRootMotion.Append(total);
		}
		renderer->PendingRootMotionTime += seconds;
#else
		(void)scene;
		(void)nextFadeBefore;
		(void)seconds;
#endif
	}

	// ── Diagnostics ──────────────────────────────────────────────────

	void AnimatorRuntime::ReportModelClipProblems(const std::string& ownerName) {
		if (!m_HasModelClips || !m_Controller) return;
		std::vector<std::string> problems;
#if FUNKE_WITH_3D
		if (m_Rig == entt::null) {
			problems.push_back("plays model clips, but no Skinned Mesh Renderer was found on '" + ownerName + "' or its children");
		}
		else if (!m_RigData) {
			problems.push_back("plays model clips, but its Skinned Mesh Renderer has no animated model");
		}
		else {
			std::string available;
			for (const SkeletalClip& clip : m_RigData->Clips) available += (available.empty() ? "" : ", ") + clip.Name;
			std::unordered_set<std::string> reported;
			for (const Layer& layer : m_Layers) {
				for (size_t i = 0; i < layer.Graph->States.size() && i < layer.Slots.size(); ++i) {
					for (uint32_t m = 0; m < layer.Slots[i].Count; ++m) {
						const size_t slot = layer.Slots[i].Begin + m;
						const std::string& name = m_SlotModelName[slot];
						if (name.empty() || m_SlotModelClip[slot] >= 0 || !reported.insert(name).second) continue;
						problems.push_back(LayerPrefix(layer.Settings) + "State '" + layer.Graph->States[i].Name + "': model clip '" + name
							+ "' is not in " + m_RigModelName + " (" + (available.empty() ? std::string("it has no clips") : "it has: " + available) + ")");
					}
				}
			}
		}
#else
		problems.push_back("plays model clips, which need the 3D module");
#endif
		for (std::string& problem : problems) {
			WarnOnce("Animator on '" + ownerName + "': " + problem);
			m_BindingErrors.push_back(std::move(problem));
		}
	}

	void AnimatorRuntime::ReportBlendTreeProblems(const std::string& ownerName) {
		if (!m_Controller) return;
		for (const Layer& layer : m_Layers) {
			for (const AnimatorState& state : layer.Graph->States) {
				if (!state.UsesBlendTree) continue;
				const std::string where = LayerPrefix(layer.Settings) + "State '" + state.Name + "': blend tree ";
				std::vector<std::string> problems;
				const int p = m_Controller->FindParameter(state.BlendTree.Parameter);
				if (state.BlendTree.Parameter.empty()) {
					problems.push_back(where + "has no parameter; it plays the lowest motion");
				}
				else if (p < 0) {
					problems.push_back(where + "parameter '" + state.BlendTree.Parameter + "' does not exist; it reads 0");
				}
				else {
					const AnimatorParameterType type = m_Controller->Parameters[static_cast<size_t>(p)].Type;
					if (type != AnimatorParameterType::Float && type != AnimatorParameterType::Int) {
						problems.push_back(where + "parameter '" + state.BlendTree.Parameter + "' is a "
							+ AnimatorParameterTypeToString(type) + "; it needs a Float or Int and reads 0");
					}
				}
				if (state.BlendTree.Motions.empty()) problems.push_back(where + "has no motions; the state is empty");
				for (size_t m = 0; m < state.BlendTree.Motions.size(); ++m) {
					const AnimatorBlendMotion& motion = state.BlendTree.Motions[m];
					const std::string label = where + "motion " + std::to_string(m + 1) + " ";
					// Model clips are checked against the rig in ReportModelClipProblems.
					if (motion.ModelClip.empty()) {
						if (motion.Clip == 0) problems.push_back(label + "has no clip and is skipped");
						else if (!AnimationClipLibrary::Get(motion.Clip)) problems.push_back(label + "clip " + std::to_string(motion.Clip) + " could not be loaded and is skipped");
					}
					if (!(motion.Speed > 0.0f)) problems.push_back(label + "speed must be above 0; it plays at " + std::to_string(k_MinMotionSpeed));
				}
				for (std::string& problem : problems) {
					WarnOnce("Animator on '" + ownerName + "': " + problem);
					m_BindingErrors.push_back(std::move(problem));
				}
			}
		}
	}

	void AnimatorRuntime::ReportLayerProblems(Entity owner, Detail::AnimationBindingIndex& index) {
		if (!m_Controller || m_Controller->Layers.empty()) return;
		std::vector<std::string> problems;
		if (m_Controller->Layers.size() > static_cast<size_t>(k_MaxAnimatorLayers)) {
			problems.push_back("has " + std::to_string(m_Controller->Layers.size()) + " layers; only the first "
				+ std::to_string(k_MaxAnimatorLayers) + " play");
		}
		for (const Layer& layer : m_Layers) {
			if (!layer.Settings) continue;
			const AnimatorLayer& settings = *layer.Settings;
			const std::string where = LayerPrefix(&settings);
			if (!settings.WeightParameter.empty()) {
				const int p = m_Controller->FindParameter(settings.WeightParameter);
				if (p < 0) problems.push_back(where + "weight parameter '" + settings.WeightParameter + "' does not exist; it uses Weight");
				else if (m_Controller->Parameters[static_cast<size_t>(p)].Type != AnimatorParameterType::Float) {
					problems.push_back(where + "weight parameter '" + settings.WeightParameter + "' is not a Float; it uses Weight");
				}
			}
			for (const std::string& path : settings.Mask.Paths) {
				if (!index.ResolvePath(owner, path).IsValid()) problems.push_back(where + "mask path '" + path + "' matches no child entity");
			}
#if FUNKE_WITH_3D
			if (m_RigData) {
				for (const std::string& bone : settings.Mask.Bones) {
					if (m_RigData->FindNode(bone) < 0) problems.push_back(where + "mask bone '" + bone + "' is not in " + m_RigModelName);
				}
			}
#endif
		}
		for (std::string& problem : problems) {
			WarnOnce("Animator on '" + owner.GetName() + "': " + problem);
			m_BindingErrors.push_back(std::move(problem));
		}
	}

	// ── Bindings ─────────────────────────────────────────────────────

	void AnimatorRuntime::Rebind(Scene& scene, Entity owner) {
		Detail::AnimationBindingIndex index;
		m_Targets.Clear();
		m_Bindings.assign(m_SlotClips.size(), {});
		m_BindingErrors.clear();
		m_WaitingScripts.clear();
		m_WaitingScriptListGeneration = GetScriptListGeneration();
		for (size_t s = 0; s < m_SlotClips.size(); ++s) {
			const AnimationClip* clip = m_SlotClips[s].get();
			if (!clip) continue;
			m_Bindings[s].resize(clip->Tracks.size());
			for (size_t t = 0; t < clip->Tracks.size(); ++t) {
				const AnimationTrack& track = clip->Tracks[t];
				std::string error;
				int channel = -1;
				Detail::AnimationScriptWait wait = Detail::AnimationScriptWait::None;
				EntityHandle entity = entt::null;
				const int target = m_Targets.Resolve(scene, owner, track, channel, error, &index, &wait, &entity);
				if (target < 0) {
					const std::string where = (track.Path.empty() ? std::string{} : track.Path + ": ") + track.Component + "." + track.Property;
					m_BindingErrors.push_back(where + " - " + error);
					if (wait != Detail::AnimationScriptWait::None) {
						const bool known = std::any_of(m_WaitingScripts.begin(), m_WaitingScripts.end(),
							[&](const WaitingScript& w) { return w.Entity == entity && w.Class == track.Component; });
						if (!known) m_WaitingScripts.push_back({ entity, track.Component, wait });
					}
					// An attached script without an instance yet binds once it has one: not worth a warning.
					if (wait != Detail::AnimationScriptWait::Instance)
						WarnOnce("Animator on '" + owner.GetName() + "' skips track " + where + " (" + error + ")");
					continue;
				}
				const PropertyType type = m_Targets.GetType(target);
				if (m_Targets.GetRotation(target) == RotationProperty::None
					&& track.RotationMode != RotationInterpolation::EulerMultiTurn) {
					m_BindingErrors.push_back(track.Component + "." + track.Property + " - rotation mode requires rotation property metadata");
					continue;
				}
				if (!track.IsDiscrete() && !IsCurveAnimatable(type)) {
					const std::string where = track.Component + "." + track.Property;
					m_BindingErrors.push_back(where + " - needs discrete keys");
					WarnOnce("Animator on '" + owner.GetName() + "' skips curve track " + where + " (property only takes discrete keys)");
					continue;
				}
				m_Bindings[s][t] = { target, std::max(channel, 0) };
			}
		}
		const size_t targetCount = m_Targets.GetTargets().size();
		m_RotationBindings.assign(m_SlotClips.size(), std::vector<AnimationRotationBinding>(targetCount));
		for (size_t s = 0; s < m_SlotClips.size(); ++s) {
			const AnimationClip* clip = m_SlotClips[s].get();
			if (!clip) continue;
			std::vector<bool> invalid(targetCount, false);
			for (size_t t = 0; t < clip->Tracks.size(); ++t) {
				const TrackBinding& binding = m_Bindings[s][t];
				if (binding.Target < 0) continue;
				const RotationProperty representation = m_Targets.GetRotation(binding.Target);
				if (representation == RotationProperty::None) continue;
				auto& rotation = m_RotationBindings[s][static_cast<size_t>(binding.Target)];
				const AnimationTrack& track = clip->Tracks[t];
				if (!rotation.Active) {
					rotation.Mode = representation == RotationProperty::Quaternion ? RotationInterpolation::Quaternion : track.RotationMode;
					rotation.Active = true;
				}
				if (binding.Channel >= AnimationChannelCount(m_Targets.GetType(binding.Target))
					|| rotation.Tracks[static_cast<size_t>(binding.Channel)]) {
					invalid[static_cast<size_t>(binding.Target)] = true;
					continue;
				}
				rotation.Tracks[static_cast<size_t>(binding.Channel)] = &track;
			}
			for (size_t target = 0; target < targetCount; ++target) {
				auto& rotation = m_RotationBindings[s][target];
				if (!rotation.Active) continue;
				std::string error = "duplicate or invalid rotation channel";
				if (invalid[target] || !ValidateAnimationRotation(rotation, m_Targets.GetRotation(static_cast<int>(target)),
					m_Targets.GetType(static_cast<int>(target)), error)) {
					const AnimationTarget& bound = m_Targets.GetTargets()[target];
					std::string path;
					for (const AnimationTrack* track : rotation.Tracks) {
						if (track) { path = track->Path; break; }
					}
					m_BindingErrors.push_back((path.empty() ? std::string{} : path + ": ") + bound.Component + "." + bound.Property + " - " + error);
					WarnOnce("Animator skips " + bound.Component + "." + bound.Property + " (" + error + ")");
					rotation.Active = false;
				}
			}
		}

		// Only where someone can rename the children: finding a clash looks at every sibling.
		if (Application::IsEditor()) {
			for (const AnimationPathProblem& problem : FindAnimationPathProblems(owner)) {
				if (!problem.Ambiguous) continue;
				m_BindingErrors.push_back(problem.Describe());
				WarnOnce("Animator on '" + owner.GetName() + "': " + problem.Describe());
			}
		}

		// Entity masks: which targets each extra layer may write. A path includes its children; "" is the owner alone.
		for (Layer& layer : m_Layers) {
			layer.TargetMask.clear();
			if (!layer.Settings || layer.Settings->Mask.Paths.empty()) continue;
			layer.TargetMask.assign(targetCount, 0);
			bool ownerOnly = false;
			std::unordered_set<EntityHandle> roots;
			for (const std::string& path : layer.Settings->Mask.Paths) {
				if (path.empty()) { ownerOnly = true; continue; }
				const Entity root = index.ResolvePath(owner, path);
				if (root.IsValid()) roots.insert(root.GetHandle());
			}
			for (size_t t = 0; t < targetCount; ++t) {
				const EntityHandle entity = m_Targets.GetTargets()[t].EntityId;
				if (ownerOnly && entity == owner.GetHandle()) layer.TargetMask[t] = 1;
				if (roots.empty() || !scene.IsValid(entity)) continue;
				for (Entity current = scene.GetEntity(entity); current.IsValid(); current = current.GetParent()) {
					if (roots.contains(current.GetHandle())) {
						layer.TargetMask[t] = 1;
						break;
					}
				}
			}
		}

		if (m_HasBlendTrees) ReportBlendTreeProblems(owner.GetName());
		ReportModelClipProblems(owner.GetName());
		ReportLayerProblems(owner, index);
		// A standalone clip driving one transform property needs no cross-layer accumulators.
		// The fast path skips EnsureBindings, which retries the waiting script tracks.
		m_DirectTransform = m_WaitingScripts.empty() && m_ControllerGuid == 0 && targetCount == 1 && m_Targets.GetTargets()[0].IsTransform
			&& m_Targets.GetRotation(0) == RotationProperty::None && m_SlotClips.size() == 1 && m_SlotClips[0];
		if (m_DirectTransform) {
			uint32_t channels = 0;
			for (size_t t = 0; t < m_Bindings[0].size(); ++t) {
				const auto& binding = m_Bindings[0][t];
				if (binding.Target != 0 || binding.Channel < 0 || binding.Channel > 3 || (channels & (1u << binding.Channel))
					|| m_SlotClips[0]->Tracks[t].IsDiscrete()) {
					m_DirectTransform = false;
					break;
				}
				channels |= 1u << binding.Channel;
				m_DirectChannels[t] = static_cast<uint8_t>(binding.Channel);
			}
		}
		m_Accumulators.assign(targetCount, {});
		m_RegistryGeneration = SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration();
		m_BoundOwner = owner.GetHandle();
		m_BindingsDirty = false;
	}

	void AnimatorRuntime::CheckWaitingScripts(Scene& scene) {
		const uint64_t listGeneration = GetScriptListGeneration();
		const bool listChanged = listGeneration != m_WaitingScriptListGeneration;
		m_WaitingScriptListGeneration = listGeneration;
		for (WaitingScript& waiting : m_WaitingScripts) {
			if (waiting.Wait == Detail::AnimationScriptWait::Attach && !listChanged) continue;
			bool attached = false;
			if (FindAnimationScript(scene, waiting.Entity, waiting.Class, &attached)) {
				m_BindingsDirty = true;
				return;
			}
			if (attached) waiting.Wait = Detail::AnimationScriptWait::Instance;
		}
	}

	void AnimatorRuntime::EnsureBindings(Scene& scene, Entity owner) {
		if (!m_BindingsDirty && !m_WaitingScripts.empty()) CheckWaitingScripts(scene);
		if (m_BindingsDirty || m_BoundOwner != owner.GetHandle()
			|| m_RegistryGeneration != SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration()) {
			Rebind(scene, owner);
		}
	}

	// ── Playback ─────────────────────────────────────────────────────

	void AnimatorRuntime::Update(Scene& scene, Entity owner, float dt, bool fireEvents, bool writePose, float playbackSeconds) {
		if (!m_Controller) return;
		// Standalone transform clips have one unit-speed state and no graph transitions.
		// Keep playback windows current even on frames when culling skips the pose.
		if (m_DirectTransform && !m_BindingsDirty && m_BoundOwner == owner.GetHandle()
			&& !m_Machine.IsInTransition() && m_Machine.GetCurrentState() == 0 && m_Machine.IsInitialized()
			&& m_RegistryGeneration == SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration()) {
			m_Machine.AdvanceCurrent(dt);
			if (writePose) WriteDirectTransform(scene);
			if (fireEvents && !m_SlotClips[0]->Events.empty()) FireEvents(scene, owner);
			return;
		}
		// Model clip lengths (and so exit times) need the rig before the clocks advance.
		SyncRig(scene, owner);
		// Clock rates and layer weights follow the parameters the scripts set since the last frame.
		RefreshLayerWeights();
		if (m_HasBlendTrees) RefreshBlendTrees();
		const float fadeBefore = m_Machine.IsInTransition() ? m_Machine.GetTransitionProgress() : 0.0f;
		// The base layer first: a trigger it consumes is gone for the layers above.
		for (Layer& layer : m_Layers) MachineOf(layer).UpdateInternal(*layer.Graph, layer.Infos, dt, &layer.Transitions);
		QueueRootMotion(scene, fadeBefore, playbackSeconds < 0.0f ? std::abs(dt) : playbackSeconds);
		if (writePose) Apply(scene, owner);
		if (fireEvents) FireEvents(scene, owner);
	}

	void AnimatorRuntime::WriteDirectTransform(Scene& scene) {
		const auto& clip = *m_SlotClips[0];
		const float time = AnimatorStateMachine::ToClipTime(m_Machine.m_Current.Time, { clip.Length, clip.Loop });
		PropertyValue value;
		if (!m_Targets.Read(scene, 0, value)) {
			m_BindingsDirty = true;
			return;
		}
		for (size_t t = 0; t < clip.Tracks.size(); ++t) {
			const int channel = m_DirectChannels[t];
			const float present = ReadAnimationChannel(value, channel);
			const float sample = clip.Tracks[t].Curve.Evaluate(time);
			// Match the full-weight blend in WritePose, including float rounding.
			WriteAnimationChannel(value, channel, present + (sample - present));
		}
		if (!m_Targets.Write(scene, 0, value)) m_BindingsDirty = true;
	}

	void AnimatorRuntime::Apply(Scene& scene, Entity owner) {
		if (!m_Controller) return;
		if (!m_Machine.IsInitialized()) m_Machine.Reset(*m_Controller);
		if (m_Layers.empty()) RebuildLayers(nullptr);
		SyncRig(scene, owner);
		EnsureBindings(scene, owner);
		if (m_DirectTransform && !m_Machine.IsInTransition() && m_Machine.GetCurrentState() == 0) {
			WriteDirectTransform(scene);
			return;
		}
		RefreshLayerWeights();
		if (m_HasBlendTrees) RefreshBlendTrees();
		for (Layer& layer : m_Layers) {
			MachineOf(layer).GetSamples(layer.Infos, layer.Samples);
			ExpandSamples(layer, layer.Samples, layer.SlotSamples);
		}
		WritePose(scene, owner);
	}

	void AnimatorRuntime::ApplyStatePose(Scene& scene, Entity owner, int state, float clipTime) {
		if (!m_Controller || m_Layers.empty() || state < 0 || state >= static_cast<int>(m_Layers[0].Slots.size())) return;
		SyncRig(scene, owner);
		EnsureBindings(scene, owner);
		Layer& base = m_Layers[0];
		if (IsBlendTree(base, state)) {
			RefreshBlendTrees();
			base.Samples.assign(1, { state, std::clamp(clipTime, 0.0f, 1.0f), 1.0f });
		}
		else {
			const StateSlots slots = base.Slots[static_cast<size_t>(state)];
			const float length = slots.Count > 0 ? m_SlotLength[slots.Begin] : 0.0f;
			base.Samples.assign(1, { state, std::clamp(clipTime, 0.0f, std::max(length, 0.0f)), 1.0f });
		}
		ExpandSamples(base, base.Samples, base.SlotSamples);
		// Scrubbing shows that one state; the other layers stay out of it.
		for (size_t l = 1; l < m_Layers.size(); ++l) m_Layers[l].SlotSamples.clear();
		const float savedWeight = base.Weight;
		base.Weight = 1.0f;
		WritePose(scene, owner);
		base.Weight = savedWeight;
	}

	void AnimatorRuntime::WritePose(Scene& scene, Entity owner) {
		WriteRigPose(scene, owner);

		const size_t targetCount = m_Targets.GetTargets().size();
		m_TargetState.assign(targetCount, 0);
		m_TargetValues.resize(targetCount);
		m_TargetOriginal.resize(targetCount);
		if (m_Accumulators.size() != targetCount) m_Accumulators.assign(targetCount, {});
		// Read once, composed by every layer in memory, written once: setters run at most once per frame.
		auto load = [&](size_t target) {
			if (m_TargetState[target] & k_TargetRead) return true;
			if (!m_Targets.Read(scene, static_cast<int>(target), m_TargetValues[target])) {
				m_BindingsDirty = true;
				return false;
			}
			m_TargetOriginal[target] = m_TargetValues[target];
			m_TargetState[target] |= k_TargetRead;
			return true;
		};

		for (const Layer& layer : m_Layers) {
			const float layerWeight = layer.Weight;
			if (layerWeight <= 0.0f || layer.SlotSamples.empty()) continue;
			const bool additive = layer.Settings && layer.Settings->Blending == AnimatorLayerBlending::Additive;
			auto allowed = [&](size_t target) { return layer.TargetMask.empty() || (target < layer.TargetMask.size() && layer.TargetMask[target]); };

			for (Accumulator& acc : m_Accumulators) acc = {};
			for (const SlotSample& sample : layer.SlotSamples) {
				if (sample.Slot < 0 || sample.Slot >= static_cast<int>(m_SlotClips.size())) continue;
				const AnimationClip* clip = m_SlotClips[static_cast<size_t>(sample.Slot)].get();
				if (!clip || sample.Weight <= 0.0f) continue;
				const auto& bindings = m_Bindings[static_cast<size_t>(sample.Slot)];
				for (size_t t = 0; t < clip->Tracks.size() && t < bindings.size(); ++t) {
					const TrackBinding& binding = bindings[t];
					if (binding.Target < 0 || !allowed(static_cast<size_t>(binding.Target))) continue;
					if (m_Targets.GetRotation(binding.Target) != RotationProperty::None) continue;
					Accumulator& acc = m_Accumulators[static_cast<size_t>(binding.Target)];
					const AnimationTrack& track = clip->Tracks[t];
					if (track.IsDiscrete()) {
						// Discrete values cannot blend; the heavier sample wins. Additive layers have no difference to add.
						if (!additive && sample.Weight > acc.DiscreteWeight) {
							acc.DiscreteWeight = sample.Weight;
							acc.Discrete = DiscreteValueAt(track, sample.ClipTime);
						}
						continue;
					}
					const size_t channel = static_cast<size_t>(std::clamp(binding.Channel, 0, 3));
					acc.Sum[channel] += track.Curve.Evaluate(sample.ClipTime) * sample.Weight;
					if (additive) acc.ReferenceSum[channel] += track.Curve.Evaluate(0.0f) * sample.Weight;
					acc.Weight[channel] += sample.Weight;
					acc.ChannelMask |= static_cast<uint8_t>(1u << channel);
				}
			}

			for (size_t i = 0; i < targetCount; ++i) {
				const RotationProperty representation = m_Targets.GetRotation(static_cast<int>(i));
				if (representation != RotationProperty::None) {
					if (!allowed(i)) continue;
					const bool any = std::any_of(layer.SlotSamples.begin(), layer.SlotSamples.end(), [&](const SlotSample& sample) {
						return sample.Slot >= 0 && sample.Slot < static_cast<int>(m_RotationBindings.size()) && sample.Weight > 0.0f
							&& m_RotationBindings[static_cast<size_t>(sample.Slot)][i].Active;
					});
					if (!any || !load(i)) continue;
					PropertyValue& current = m_TargetValues[i];
					const PropertyValue base = current;
					PropertyValue result = base;
					PropertyValue reference = base;
					float totalWeight = 0.0f;
					RotationInterpolation mode = RotationInterpolation::EulerMultiTurn;
					for (const SlotSample& sample : layer.SlotSamples) {
						if (sample.Slot < 0 || sample.Slot >= static_cast<int>(m_RotationBindings.size()) || sample.Weight <= 0.0f) continue;
						const auto& binding = m_RotationBindings[static_cast<size_t>(sample.Slot)][i];
						if (!binding.Active) continue;
						mode = binding.Mode;
						const PropertyValue pose = EvaluateAnimationRotation(binding, representation, base, sample.ClipTime);
						totalWeight += sample.Weight;
						const bool first = totalWeight == sample.Weight;
						// Samples are source then destination; the incoming clip chooses the transition mode.
						result = first ? pose : BlendAnimationRotation(result, pose, sample.Weight / totalWeight, representation, mode);
						if (additive) {
							const PropertyValue start = EvaluateAnimationRotation(binding, representation, base, 0.0f);
							reference = first ? start : BlendAnimationRotation(reference, start, sample.Weight / totalWeight, representation, mode);
						}
					}
					if (totalWeight <= 0.0f) continue;
					if (totalWeight < 1.0f) {
						result = BlendAnimationRotation(base, result, totalWeight, representation, mode);
						if (additive) reference = BlendAnimationRotation(base, reference, totalWeight, representation, mode);
					}
					if (additive && representation == RotationProperty::EulerDegrees) {
						for (int channel = 0; channel < AnimationChannelCount(m_Targets.GetType(static_cast<int>(i))); ++channel) {
							const float delta = ReadAnimationChannel(result, channel) - ReadAnimationChannel(reference, channel);
							WriteAnimationChannel(current, channel, ReadAnimationChannel(current, channel) + layerWeight * delta);
						}
					}
					else {
						if (additive) WarnOnce("Animator: additive layers can't add to quaternion property " + m_Targets.GetTargets()[i].Component
							+ "." + m_Targets.GetTargets()[i].Property + "; it is overridden instead");
						current = layerWeight >= 1.0f ? result : BlendAnimationRotation(current, result, layerWeight, representation, mode);
					}
					m_TargetState[i] |= k_TargetChanged;
					continue;
				}

				const Accumulator& acc = m_Accumulators[i];
				if (acc.ChannelMask == 0 && !acc.Discrete) continue;
				if (!load(i)) continue;
				PropertyValue& current = m_TargetValues[i];
				const PropertyType type = m_Targets.GetType(static_cast<int>(i));
				// Discrete keys switch, so an override layer takes over once it weighs at least half.
				if (acc.Discrete && layerWeight >= 0.5f) {
					PropertyValue parsed = PropertyValue::FromString(type, *acc.Discrete);
					parsed.Type = type;
					if (!(parsed == current)) {
						current = std::move(parsed);
						m_TargetState[i] |= k_TargetChanged;
					}
				}
				for (int channel = 0; channel < 4; ++channel) {
					if (!(acc.ChannelMask & (1u << channel))) continue;
					const size_t c = static_cast<size_t>(channel);
					const float present = ReadAnimationChannel(current, channel);
					float value;
					if (additive) {
						value = present + layerWeight * (acc.Sum[c] - acc.ReferenceSum[c]);
					}
					else {
						// A property only one side of a crossfade animates blends against its present value.
						float layerValue = acc.Sum[c];
						if (acc.Weight[c] < 1.0f) layerValue += (1.0f - acc.Weight[c]) * present;
						value = present + layerWeight * (layerValue - present);
					}
					WriteAnimationChannel(current, channel, value);
					m_TargetState[i] |= k_TargetChanged;
				}
			}
		}

		for (size_t i = 0; i < targetCount; ++i) {
			if (!(m_TargetState[i] & k_TargetChanged)) continue;
			if (!m_Targets.Write(scene, static_cast<int>(i), m_TargetValues[i])) m_BindingsDirty = true;
		}
	}

	void AnimatorRuntime::FireEvents(Scene& scene, Entity owner) {
		auto& registry = scene.GetRegistry();
		const EntityHandle handle = owner.GetHandle();

		for (size_t l = 0; l < m_Layers.size(); ++l) {
			// A layer weighted out plays silently too.
			if (m_Layers[l].Weight <= 0.0f) continue;
			// Re-fetched per window: an event handler may swap the controller, which rebuilds the layers.
			for (size_t w = 0;; ++w) {
				if (l >= m_Layers.size()) return;
				const Layer& current = m_Layers[l];
				const std::vector<AnimatorPlaybackWindow>& windows = MachineOf(current).GetLastWindows();
				if (w >= windows.size()) break;
				const AnimatorPlaybackWindow stateWindow = windows[w];
				if (stateWindow.State < 0 || stateWindow.State >= static_cast<int>(current.Slots.size())) continue;
				// A blend tree fires the events of its heaviest motion only, so a walk/run mix doesn't step twice.
				const int slot = DominantSlot(current, stateWindow.State);
				if (slot < 0) continue;
				const AnimationClip* clip = m_SlotClips[static_cast<size_t>(slot)].get();
				if (!clip || clip->Events.empty()) continue;
				const bool loop = current.Infos[static_cast<size_t>(stateWindow.State)].Loop;
				AnimatorPlaybackWindow window = stateWindow;
				if (IsBlendTree(current, stateWindow.State)) {
					// The tree's window is in cycles; the clip's events are in its own seconds.
					window.From *= clip->Length;
					window.To *= clip->Length;
				}

				AnimatorStateMachine::ForEachEventInWindow(*clip, loop, window, [&](const AnimationEvent& e) {
					const auto& callbacks = ScriptEngine::GetCallbacks();
					if (!callbacks.InvokeScriptMethodByName) return;
					ScriptComponent* scripts = registry.valid(handle) ? registry.try_get<ScriptComponent>(handle) : nullptr;
					if (!scripts) return;
					bool handled = false;
					// Index loop: the event may add or remove scripts.
					for (size_t i = 0; i < scripts->Scripts.size(); ++i) {
						const ScriptInstance& script = scripts->Scripts[i];
						if (!script.HasManagedInstance() || !script.HasEnabled()) continue;
						const std::string className = script.GetClassName();
						const int32_t gcHandle = static_cast<int32_t>(script.GetGCHandle());

						auto [it, inserted] = m_EventMethods.try_emplace(className);
						if (inserted) {
							for (const std::string& entry : InspectorEvents::GetInvokableMethods(className)) {
								const size_t colon = entry.rfind(':');
								if (colon == std::string::npos) continue;
								int kind = 0;
								std::from_chars(entry.data() + colon + 1, entry.data() + entry.size(), kind);
								it->second[entry.substr(0, colon)] = static_cast<uint8_t>(kind);
							}
						}
						const auto method = it->second.find(e.Function);
						if (method == it->second.end()) continue;
						callbacks.InvokeScriptMethodByName(gcHandle, e.Function.c_str(), method->second, e.Argument.c_str());
						handled = true;
						scripts = registry.valid(handle) ? registry.try_get<ScriptComponent>(handle) : nullptr;
						if (!scripts) return;
					}
					if (!handled) WarnOnce("Animation event '" + e.Function + "' on '" + owner.GetName() + "' found no public method on its scripts");
				});
			}
		}
	}

	// ── Queries and script API ───────────────────────────────────────

	AnimatorStateMachine* AnimatorRuntime::GetLayerMachine(size_t layer) {
		if (layer < m_Layers.size()) return &MachineOf(m_Layers[layer]);
		return layer == 0 ? &m_Machine : nullptr;
	}

	const AnimatorStateMachine* AnimatorRuntime::GetLayerMachine(size_t layer) const {
		if (layer < m_Layers.size()) return &MachineOf(m_Layers[layer]);
		return layer == 0 ? &m_Machine : nullptr;
	}

	std::span<const AnimatorStateClipInfo> AnimatorRuntime::GetLayerClipInfos(size_t layer) const {
		return layer < m_Layers.size() ? std::span<const AnimatorStateClipInfo>(m_Layers[layer].Infos) : std::span<const AnimatorStateClipInfo>{};
	}

	float AnimatorRuntime::GetLayerWeight(size_t layer) const {
		return layer < m_Layers.size() ? m_Layers[layer].Weight : 0.0f;
	}

	const AnimationClip* AnimatorRuntime::GetStateClip(int state, size_t layer) const {
		if (layer >= m_Layers.size()) return nullptr;
		const int slot = DominantSlot(m_Layers[layer], state);
		return slot >= 0 && slot < static_cast<int>(m_SlotClips.size()) ? m_SlotClips[static_cast<size_t>(slot)].get() : nullptr;
	}

	std::span<const float> AnimatorRuntime::GetBlendWeights(int state, size_t layer) const {
		if (layer >= m_Layers.size()) return {};
		const Layer& data = m_Layers[layer];
		if (!IsBlendTree(data, state) || state >= static_cast<int>(data.Slots.size())) return {};
		const StateSlots slots = data.Slots[static_cast<size_t>(state)];
		if (slots.Begin + slots.Count > m_SlotWeights.size()) return {};
		return std::span<const float>(m_SlotWeights.data() + slots.Begin, slots.Count);
	}

	int AnimatorRuntime::FindState(const std::string& name) const {
		return m_Controller ? m_Controller->FindState(name) : -1;
	}

	std::string AnimatorRuntime::GetCurrentStateName() const {
		const int state = m_Machine.GetCurrentState();
		if (!m_Controller || state < 0 || state >= static_cast<int>(m_Controller->States.size())) return {};
		return m_Controller->States[static_cast<size_t>(state)].Name;
	}

	void AnimatorRuntime::WarnOnce(const std::string& message) {
		if (m_Warned.insert(message).second) FNK_CORE_WARN_TAG("Animator", "{}", message);
	}

	void AnimatorRuntime::WarnParameter(const std::string& name, const char* type) {
		WarnOnce(std::string("Animator has no ") + type + " parameter '" + name + "'");
	}

	void AnimatorRuntime::SetFloat(const std::string& name, float value) {
		if (!m_Machine.SetFloat(name, value)) WarnParameter(name, "Float");
	}

	void AnimatorRuntime::SetInt(const std::string& name, int value) {
		if (!m_Machine.SetInt(name, value)) WarnParameter(name, "Int");
	}

	void AnimatorRuntime::SetBool(const std::string& name, bool value) {
		if (!m_Machine.SetBool(name, value)) WarnParameter(name, "Bool");
	}

	void AnimatorRuntime::SetTrigger(const std::string& name) {
		if (!m_Machine.SetTrigger(name)) WarnParameter(name, "Trigger");
	}

	void AnimatorRuntime::ResetTrigger(const std::string& name) {
		if (!m_Machine.ResetTrigger(name)) WarnParameter(name, "Trigger");
	}

	bool AnimatorRuntime::Play(const std::string& state, float normalizedTime) {
		const int index = FindState(state);
		if (index < 0) {
			WarnOnce("Animator has no state '" + state + "'");
			return false;
		}
		return m_Machine.Play(index, normalizedTime, GetClipInfos());
	}

	bool AnimatorRuntime::CrossFade(const std::string& state, float duration) {
		const int index = FindState(state);
		if (index < 0) {
			WarnOnce("Animator has no state '" + state + "'");
			return false;
		}
		return m_Machine.CrossFade(index, duration);
	}

}
