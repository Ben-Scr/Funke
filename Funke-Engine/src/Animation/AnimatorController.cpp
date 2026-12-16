#include "pch.hpp"
#include "Animation/AnimatorController.hpp"

#include "Animation/JsonAssetCache.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <unordered_map>
#include <unordered_set>

namespace Funke {
	namespace {
		float ReadFloat(const Json::Value& object, std::string_view key, float fallback) {
			const Json::Value* v = object.FindMember(key);
			return v ? static_cast<float>(v->AsDoubleOr(fallback)) : fallback;
		}

		std::string ReadString(const Json::Value& object, std::string_view key) {
			const Json::Value* v = object.FindMember(key);
			return v ? v->AsStringOr() : std::string{};
		}

		std::vector<std::string> ReadStrings(const Json::Value* v) {
			std::vector<std::string> out;
			if (!v || !v->IsArray()) return out;
			for (const Json::Value& item : v->GetArray()) {
				if (item.IsString()) out.push_back(item.AsStringOr());
			}
			return out;
		}

		Json::Value StringsToJson(const std::vector<std::string>& values) {
			Json::Value v = Json::Value::MakeArray();
			for (const std::string& s : values) v.Append(Json::Value(s));
			return v;
		}

		uint64_t ReadGuid(const Json::Value* v) {
			if (!v) return 0;
			if (v->IsNumber()) return v->AsUInt64Or(0);
			const std::string text = v->AsStringOr();
			uint64_t guid = 0;
			std::from_chars(text.data(), text.data() + text.size(), guid);
			return guid;
		}

		Json::Value Vec2ToJson(const glm::vec2& value) {
			Json::Value v = Json::Value::MakeArray();
			v.Append(Json::Value(value.x));
			v.Append(Json::Value(value.y));
			return v;
		}

		glm::vec2 Vec2FromJson(const Json::Value* v, const glm::vec2& fallback) {
			if (!v || !v->IsArray() || v->GetArray().size() < 2) return fallback;
			return { static_cast<float>(v->GetArray()[0].AsDoubleOr(fallback.x)), static_cast<float>(v->GetArray()[1].AsDoubleOr(fallback.y)) };
		}

		AnimatorParameterType ParameterTypeFromString(const std::string& name) {
			if (name == "int") return AnimatorParameterType::Int;
			if (name == "bool") return AnimatorParameterType::Bool;
			if (name == "trigger") return AnimatorParameterType::Trigger;
			return AnimatorParameterType::Float;
		}

		AnimatorConditionMode ConditionModeFromString(const std::string& name) {
			if (name == "greater") return AnimatorConditionMode::Greater;
			if (name == "less") return AnimatorConditionMode::Less;
			if (name == "equals") return AnimatorConditionMode::Equals;
			if (name == "notEquals") return AnimatorConditionMode::NotEquals;
			if (name == "ifNot") return AnimatorConditionMode::IfNot;
			return AnimatorConditionMode::If;
		}

		const char* StateLoopToString(AnimatorStateLoop loop) {
			switch (loop) {
			case AnimatorStateLoop::Loop: return "loop";
			case AnimatorStateLoop::Once: return "once";
			case AnimatorStateLoop::FromClip:
			default: return "clip";
			}
		}

		AnimatorStateLoop StateLoopFromString(const std::string& name) {
			if (name == "loop") return AnimatorStateLoop::Loop;
			if (name == "once") return AnimatorStateLoop::Once;
			return AnimatorStateLoop::FromClip;
		}

		JsonAssetCache<AnimatorController>& Cache() {
			static JsonAssetCache<AnimatorController> s_Cache(&AnimatorControllerLibrary::LoadFromFile);
			return s_Cache;
		}

		bool GraphNeedsVersion2(const AnimatorGraph& graph) {
			return std::any_of(graph.States.begin(), graph.States.end(),
				[](const AnimatorState& s) { return s.UsesBlendTree || s.UsesModelClips(); });
		}

		// States, default state, node positions and transitions of one layer, into or out of object.
		void GraphToJson(const AnimatorGraph& graph, Json::Value& object) {
			Json::Value states = Json::Value::MakeArray();
			for (const AnimatorState& s : graph.States) {
				Json::Value v = Json::Value::MakeObject();
				v.AddMember("name", Json::Value(s.Name));
				v.AddMember("clip", Json::Value(std::to_string(s.Clip)));
				if (!s.ModelClip.empty()) v.AddMember("modelClip", Json::Value(s.ModelClip));
				v.AddMember("speed", Json::Value(s.Speed));
				if (s.Loop != AnimatorStateLoop::FromClip) v.AddMember("loop", Json::Value(StateLoopToString(s.Loop)));
				v.AddMember("position", Vec2ToJson(s.Position));
				// An unused tree with motions is kept too, so switching back to Blend Tree restores it.
				if (s.UsesBlendTree || !s.BlendTree.Motions.empty() || !s.BlendTree.Parameter.empty()) {
					Json::Value tree = Json::Value::MakeObject();
					tree.AddMember("type", Json::Value("1d"));
					if (!s.UsesBlendTree) tree.AddMember("enabled", Json::Value(false));
					tree.AddMember("parameter", Json::Value(s.BlendTree.Parameter));
					Json::Value motions = Json::Value::MakeArray();
					for (const AnimatorBlendMotion& m : s.BlendTree.Motions) {
						Json::Value mv = Json::Value::MakeObject();
						mv.AddMember("clip", Json::Value(std::to_string(m.Clip)));
						if (!m.ModelClip.empty()) mv.AddMember("modelClip", Json::Value(m.ModelClip));
						mv.AddMember("threshold", Json::Value(m.Threshold));
						if (m.Speed != 1.0f) mv.AddMember("speed", Json::Value(m.Speed));
						motions.Append(std::move(mv));
					}
					tree.AddMember("motions", std::move(motions));
					v.AddMember("blendTree", std::move(tree));
				}
				states.Append(std::move(v));
			}
			object.AddMember("states", std::move(states));

			const bool hasDefault = graph.DefaultState >= 0 && graph.DefaultState < static_cast<int>(graph.States.size());
			object.AddMember("defaultState", Json::Value(hasDefault ? graph.States[static_cast<size_t>(graph.DefaultState)].Name : std::string{}));
			object.AddMember("entryPosition", Vec2ToJson(graph.EntryPosition));
			object.AddMember("anyStatePosition", Vec2ToJson(graph.AnyStatePosition));

			auto stateName = [&graph](int index) -> std::string {
				return index >= 0 && index < static_cast<int>(graph.States.size()) ? graph.States[static_cast<size_t>(index)].Name : std::string{};
			};
			Json::Value transitions = Json::Value::MakeArray();
			for (const AnimatorTransition& t : graph.Transitions) {
				Json::Value v = Json::Value::MakeObject();
				if (t.From == AnimatorTransition::k_AnyState) v.AddMember("fromAny", Json::Value(true));
				else v.AddMember("from", Json::Value(stateName(t.From)));
				v.AddMember("to", Json::Value(stateName(t.To)));
				Json::Value conditions = Json::Value::MakeArray();
				for (const AnimatorCondition& c : t.Conditions) {
					Json::Value cv = Json::Value::MakeObject();
					cv.AddMember("parameter", Json::Value(c.Parameter));
					cv.AddMember("mode", Json::Value(AnimatorConditionModeToString(c.Mode)));
					if (c.Mode != AnimatorConditionMode::If && c.Mode != AnimatorConditionMode::IfNot) cv.AddMember("threshold", Json::Value(c.Threshold));
					conditions.Append(std::move(cv));
				}
				v.AddMember("conditions", std::move(conditions));
				v.AddMember("hasExitTime", Json::Value(t.HasExitTime));
				v.AddMember("exitTime", Json::Value(t.ExitTime));
				v.AddMember("duration", Json::Value(t.Duration));
				if (t.CanTransitionToSelf) v.AddMember("canTransitionToSelf", Json::Value(true));
				transitions.Append(std::move(v));
			}
			object.AddMember("transitions", std::move(transitions));
		}

		void GraphFromJson(const Json::Value& value, AnimatorGraph& graph) {
			const AnimatorGraph d{};
			std::unordered_map<std::string, int> stateIds;
			auto findState = [&](const std::string& name) {
				const auto it = stateIds.find(name);
				return it == stateIds.end() ? -1 : it->second;
			};
			if (const Json::Value* states = value.FindMember("states"); states && states->IsArray()) {
				for (const Json::Value& v : states->GetArray()) {
					if (!v.IsObject()) continue;
					AnimatorState s;
					s.Name = ReadString(v, "name");
					if (s.Name.empty() || !stateIds.emplace(s.Name, static_cast<int>(graph.States.size())).second) continue;
					s.Clip = ReadGuid(v.FindMember("clip"));
					s.ModelClip = ReadString(v, "modelClip");
					s.Speed = ReadFloat(v, "speed", 1.0f);
					s.Loop = StateLoopFromString(ReadString(v, "loop"));
					s.Position = Vec2FromJson(v.FindMember("position"), glm::vec2(static_cast<float>(graph.States.size()) * 220.0f, 0.0f));
					if (const Json::Value* tree = v.FindMember("blendTree"); tree && tree->IsObject()) {
						// "1d" is the only type so far; an unknown one loads as a plain state rather than as a wrong blend.
						const std::string type = ReadString(*tree, "type");
						const Json::Value* enabled = tree->FindMember("enabled");
						s.UsesBlendTree = (type.empty() || type == "1d") && (!enabled || enabled->AsBoolOr(true));
						s.BlendTree.Parameter = ReadString(*tree, "parameter");
						if (const Json::Value* motions = tree->FindMember("motions"); motions && motions->IsArray()) {
							for (const Json::Value& mv : motions->GetArray()) {
								if (!mv.IsObject()) continue;
								AnimatorBlendMotion m;
								m.Clip = ReadGuid(mv.FindMember("clip"));
								m.ModelClip = ReadString(mv, "modelClip");
								m.Threshold = ReadFloat(mv, "threshold", 0.0f);
								m.Speed = ReadFloat(mv, "speed", 1.0f);
								s.BlendTree.Motions.push_back(m);
							}
						}
					}
					graph.States.push_back(std::move(s));
				}
			}

			const int defaultState = findState(ReadString(value, "defaultState"));
			graph.DefaultState = defaultState >= 0 ? defaultState : 0;
			graph.EntryPosition = Vec2FromJson(value.FindMember("entryPosition"), d.EntryPosition);
			graph.AnyStatePosition = Vec2FromJson(value.FindMember("anyStatePosition"), d.AnyStatePosition);

			if (const Json::Value* transitions = value.FindMember("transitions"); transitions && transitions->IsArray()) {
				for (const Json::Value& v : transitions->GetArray()) {
					if (!v.IsObject()) continue;
					AnimatorTransition t;
					const Json::Value* fromAny = v.FindMember("fromAny");
					if (fromAny && fromAny->AsBoolOr(false)) {
						t.From = AnimatorTransition::k_AnyState;
					}
					else {
						t.From = findState(ReadString(v, "from"));
						if (t.From < 0) continue;
					}
					t.To = findState(ReadString(v, "to"));
					if (t.To < 0) continue;
					if (const Json::Value* conditions = v.FindMember("conditions"); conditions && conditions->IsArray()) {
						for (const Json::Value& cv : conditions->GetArray()) {
							if (!cv.IsObject()) continue;
							AnimatorCondition c;
							c.Parameter = ReadString(cv, "parameter");
							if (c.Parameter.empty()) continue;
							c.Mode = ConditionModeFromString(ReadString(cv, "mode"));
							c.Threshold = ReadFloat(cv, "threshold", 0.0f);
							t.Conditions.push_back(std::move(c));
						}
					}
					const Json::Value* hasExitTime = v.FindMember("hasExitTime");
					t.HasExitTime = hasExitTime ? hasExitTime->AsBoolOr(false) : false;
					t.ExitTime = std::max(ReadFloat(v, "exitTime", 1.0f), 0.0f);
					t.Duration = std::max(ReadFloat(v, "duration", 0.25f), 0.0f);
					const Json::Value* toSelf = v.FindMember("canTransitionToSelf");
					t.CanTransitionToSelf = toSelf ? toSelf->AsBoolOr(false) : false;
					graph.Transitions.push_back(std::move(t));
				}
			}
		}
	}

	bool AnimatorState::UsesModelClips() const {
		if (!UsesBlendTree) return !ModelClip.empty();
		return std::any_of(BlendTree.Motions.begin(), BlendTree.Motions.end(), [](const AnimatorBlendMotion& m) { return !m.ModelClip.empty(); });
	}

	int AnimatorGraph::FindState(const std::string& name) const {
		for (size_t i = 0; i < States.size(); ++i) {
			if (States[i].Name == name) return static_cast<int>(i);
		}
		return -1;
	}

	void AnimatorGraph::RemoveState(int index) {
		if (index < 0 || index >= static_cast<int>(States.size())) return;
		States.erase(States.begin() + index);
		std::erase_if(Transitions, [index](const AnimatorTransition& t) { return t.From == index || t.To == index; });
		for (AnimatorTransition& t : Transitions) {
			if (t.From > index) --t.From;
			if (t.To > index) --t.To;
		}
		if (DefaultState == index) DefaultState = 0;
		else if (DefaultState > index) --DefaultState;
	}

	int AnimatorController::FindParameter(const std::string& name) const {
		for (size_t i = 0; i < Parameters.size(); ++i) {
			if (Parameters[i].Name == name) return static_cast<int>(i);
		}
		return -1;
	}

	int AnimatorController::FindLayer(const std::string& name) const {
		for (size_t i = 0; i < Layers.size(); ++i) {
			if (Layers[i].Name == name) return static_cast<int>(i);
		}
		return -1;
	}

	const char* AnimatorParameterTypeToString(AnimatorParameterType type) {
		switch (type) {
		case AnimatorParameterType::Int: return "int";
		case AnimatorParameterType::Bool: return "bool";
		case AnimatorParameterType::Trigger: return "trigger";
		case AnimatorParameterType::Float:
		default: return "float";
		}
	}

	const char* AnimatorConditionModeToString(AnimatorConditionMode mode) {
		switch (mode) {
		case AnimatorConditionMode::Greater: return "greater";
		case AnimatorConditionMode::Less: return "less";
		case AnimatorConditionMode::Equals: return "equals";
		case AnimatorConditionMode::NotEquals: return "notEquals";
		case AnimatorConditionMode::IfNot: return "ifNot";
		case AnimatorConditionMode::If:
		default: return "if";
		}
	}

	const char* AnimatorLayerBlendingToString(AnimatorLayerBlending blending) {
		return blending == AnimatorLayerBlending::Additive ? "additive" : "override";
	}

	void ComputeBlendTree1DWeights(std::span<const AnimatorBlendMotion> motions, float value, std::span<const uint8_t> usable,
		std::span<float> outWeights) {
		std::fill(outWeights.begin(), outWeights.end(), 0.0f);
		const size_t count = std::min(motions.size(), outWeights.size());
		// Small fixed buffer: trees rarely have more than a handful of motions, and this runs every frame.
		constexpr size_t k_Inline = 16;
		std::array<uint32_t, k_Inline> inlineOrder{};
		std::vector<uint32_t> heapOrder;
		uint32_t* order = inlineOrder.data();
		if (count > k_Inline) {
			heapOrder.resize(count);
			order = heapOrder.data();
		}
		size_t n = 0;
		for (size_t i = 0; i < count; ++i) {
			if (usable.empty() || (i < usable.size() && usable[i] != 0)) order[n++] = static_cast<uint32_t>(i);
		}
		if (n == 0) return;
		// Stable: equal thresholds keep their list order, which decides the tie.
		std::stable_sort(order, order + n, [&](uint32_t a, uint32_t b) { return motions[a].Threshold < motions[b].Threshold; });

		// NaN or below the range: the lowest motion.
		if (!(value >= motions[order[0]].Threshold)) {
			outWeights[order[0]] = 1.0f;
			return;
		}
		// Last sorted motion whose threshold is <= value; at a shared threshold that is the one listed last.
		size_t k = 0;
		while (k + 1 < n && motions[order[k + 1]].Threshold <= value) ++k;
		if (k + 1 == n) {
			outWeights[order[k]] = 1.0f;
			return;
		}
		const float lo = motions[order[k]].Threshold;
		const float hi = motions[order[k + 1]].Threshold;
		const float t = std::clamp((value - lo) / (hi - lo), 0.0f, 1.0f);
		outWeights[order[k]] = 1.0f - t;
		outWeights[order[k + 1]] = t;
	}

	Json::Value AnimatorControllerToJson(const AnimatorController& controller) {
		Json::Value root = Json::Value::MakeObject();
		root.AddMember("type", Json::Value("AnimatorController"));
		bool usesVersion2 = !controller.Layers.empty() || GraphNeedsVersion2(controller);
		root.AddMember("version", Json::Value(usesVersion2 ? k_AnimatorControllerFormatVersion : k_AnimatorControllerLegacyFormatVersion));

		Json::Value parameters = Json::Value::MakeArray();
		for (const AnimatorParameter& p : controller.Parameters) {
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("name", Json::Value(p.Name));
			v.AddMember("type", Json::Value(AnimatorParameterTypeToString(p.Type)));
			switch (p.Type) {
			case AnimatorParameterType::Float: v.AddMember("default", Json::Value(p.DefaultFloat)); break;
			case AnimatorParameterType::Int: v.AddMember("default", Json::Value(p.DefaultInt)); break;
			case AnimatorParameterType::Bool: v.AddMember("default", Json::Value(p.DefaultBool)); break;
			case AnimatorParameterType::Trigger: break;
			}
			parameters.Append(std::move(v));
		}
		root.AddMember("parameters", std::move(parameters));
		GraphToJson(controller, root);

		if (!controller.Layers.empty()) {
			Json::Value layers = Json::Value::MakeArray();
			for (const AnimatorLayer& layer : controller.Layers) {
				Json::Value v = Json::Value::MakeObject();
				v.AddMember("name", Json::Value(layer.Name));
				v.AddMember("weight", Json::Value(layer.Weight));
				if (!layer.WeightParameter.empty()) v.AddMember("weightParameter", Json::Value(layer.WeightParameter));
				v.AddMember("blending", Json::Value(AnimatorLayerBlendingToString(layer.Blending)));
				if (!layer.Mask.IsEmpty()) {
					Json::Value mask = Json::Value::MakeObject();
					if (!layer.Mask.Bones.empty()) mask.AddMember("bones", StringsToJson(layer.Mask.Bones));
					if (!layer.Mask.Paths.empty()) mask.AddMember("paths", StringsToJson(layer.Mask.Paths));
					v.AddMember("mask", std::move(mask));
				}
				GraphToJson(layer, v);
				layers.Append(std::move(v));
			}
			root.AddMember("layers", std::move(layers));
		}
		return root;
	}

	AnimatorController AnimatorControllerFromJson(const Json::Value& value) {
		AnimatorController controller;
		if (!value.IsObject()) return controller;

		if (const Json::Value* parameters = value.FindMember("parameters"); parameters && parameters->IsArray()) {
			std::unordered_set<std::string> names;
			for (const Json::Value& v : parameters->GetArray()) {
				if (!v.IsObject()) continue;
				AnimatorParameter p;
				p.Name = ReadString(v, "name");
				if (p.Name.empty() || !names.insert(p.Name).second) continue;
				p.Type = ParameterTypeFromString(ReadString(v, "type"));
				// Only the field of the parameter's type, so a loaded controller compares equal to the saved one.
				if (const Json::Value* def = v.FindMember("default")) {
					switch (p.Type) {
					case AnimatorParameterType::Float: p.DefaultFloat = static_cast<float>(def->AsDoubleOr(0.0)); break;
					case AnimatorParameterType::Int: p.DefaultInt = def->AsIntOr(0); break;
					case AnimatorParameterType::Bool: p.DefaultBool = def->IsBool() ? def->AsBoolOr(false) : def->AsDoubleOr(0.0) != 0.0; break;
					case AnimatorParameterType::Trigger: break;
					}
				}
				controller.Parameters.push_back(std::move(p));
			}
		}
		GraphFromJson(value, controller);

		if (const Json::Value* layers = value.FindMember("layers"); layers && layers->IsArray()) {
			std::unordered_set<std::string> names;
			for (const Json::Value& v : layers->GetArray()) {
				if (!v.IsObject()) continue;
				AnimatorLayer layer;
				layer.Name = ReadString(v, "name");
				// Layers are found by name (hot reload keeps their state); unnamed or repeated ones are dropped.
				if (layer.Name.empty() || !names.insert(layer.Name).second) continue;
				layer.Weight = std::clamp(ReadFloat(v, "weight", 1.0f), 0.0f, 1.0f);
				layer.WeightParameter = ReadString(v, "weightParameter");
				layer.Blending = ReadString(v, "blending") == "additive" ? AnimatorLayerBlending::Additive : AnimatorLayerBlending::Override;
				if (const Json::Value* mask = v.FindMember("mask"); mask && mask->IsObject()) {
					layer.Mask.Bones = ReadStrings(mask->FindMember("bones"));
					layer.Mask.Paths = ReadStrings(mask->FindMember("paths"));
				}
				GraphFromJson(v, layer);
				controller.Layers.push_back(std::move(layer));
			}
		}
		return controller;
	}

	std::shared_ptr<const AnimatorController> AnimatorControllerLibrary::Get(uint64_t guid) {
		return Cache().Get(guid);
	}

	bool AnimatorControllerLibrary::LoadFromFile(const std::string& path, AnimatorController& outController) {
		if (!File::Exists(path)) return false;
		Json::Value root;
		if (!Json::TryParse(File::ReadAllText(path), root) || !root.IsObject()) {
			FNK_CORE_WARN_TAG("Animation", "Could not parse animator controller '{}'", path);
			return false;
		}
		KnownFileStamps::Record(path);
		outController = AnimatorControllerFromJson(root);
		return true;
	}

	bool AnimatorControllerLibrary::SaveToFile(const std::string& path, const AnimatorController& controller) {
		if (!File::WriteAllText(path, Json::Stringify(AnimatorControllerToJson(controller), true))) {
			FNK_CORE_ERROR_TAG("Animation", "Could not write animator controller '{}'", path);
			return false;
		}
		KnownFileStamps::Record(path);
		return true;
	}

	bool AnimatorControllerLibrary::Save(uint64_t guid, const AnimatorController& controller) {
		if (guid == 0) return false;
		const std::string path = AssetRegistry::ResolvePath(guid);
		if (path.empty() || !SaveToFile(path, controller)) return false;
		Cache().Store(guid, controller, path);
		return true;
	}

	void AnimatorControllerLibrary::Set(uint64_t guid, const AnimatorController& controller) {
		if (guid != 0) Cache().Store(guid, controller);
	}

	void AnimatorControllerLibrary::Invalidate(uint64_t guid) { Cache().Invalidate(guid); }
	size_t AnimatorControllerLibrary::ReloadChangedFromDisk() { return Cache().ReloadChangedFromDisk(); }

	size_t AnimatorControllerLibrary::GetLoadedCount() { return Cache().GetLoadedCount(); }
	void AnimatorControllerLibrary::Clear() { Cache().Clear(); }

}
