#include "pch.hpp"
#include "Animation/AnimationBinding.hpp"

#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorController.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <glm/gtc/quaternion.hpp>
#include <unordered_map>
#include <unordered_set>

namespace Funke {
	namespace {
		glm::quat RotationQuaternion(const PropertyValue& value, RotationProperty representation) {
			if (representation == RotationProperty::Quaternion) {
				const auto& v = value.FloatVec;
				const glm::quat q(v[3], v[0], v[1], v[2]);
				const float length = glm::dot(q, q);
				return std::isfinite(length) && length > 1.0e-12f ? glm::normalize(q) : glm::quat(1, 0, 0, 0);
			}
			if (value.Type == PropertyType::Vec3)
				return glm::quat(glm::radians(glm::vec3(value.FloatVec[0], value.FloatVec[1], value.FloatVec[2])));
			return glm::angleAxis(glm::radians(static_cast<float>(value.FloatValue)), glm::vec3(0, 0, 1));
		}

		PropertyValue QuaternionValue(const glm::quat& rotation, const PropertyValue& base, RotationProperty representation) {
			PropertyValue value = base;
			if (representation == RotationProperty::Quaternion) {
				value.FloatVec = { rotation.x, rotation.y, rotation.z, rotation.w };
			}
			else if (base.Type == PropertyType::Vec3) {
				const glm::vec3 euler = Transform3DComponent::ToEulerDegrees(rotation);
				value.FloatVec = { euler.x, euler.y, euler.z, 0.0f };
			}
			else {
				value.FloatValue = glm::degrees(2.0f * std::atan2(rotation.z, rotation.w));
			}
			return value;
		}

		bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
			if (a.size() != b.size()) return false;
			for (size_t i = 0; i < a.size(); ++i) {
				if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
			}
			return true;
		}

		int ChannelFromSuffix(std::string_view suffix) {
			if (suffix.size() != 1) return -1;
			switch (std::tolower(static_cast<unsigned char>(suffix[0]))) {
			case 'x': case 'r': return 0;
			case 'y': case 'g': return 1;
			case 'z': case 'b': return 2;
			case 'w': case 'a': return 3;
			default: return -1;
			}
		}

		PropertyType ScriptTagToType(std::string_view tag) {
			if (tag == "float" || tag == "double") return PropertyType::Float;
			if (tag == "int" || tag == "short" || tag == "byte" || tag == "long" || tag == "sbyte") return PropertyType::Int32;
			if (tag == "uint" || tag == "ushort" || tag == "ulong") return PropertyType::UInt32;
			if (tag == "bool") return PropertyType::Bool;
			if (tag == "string" || tag == "enum") return PropertyType::String;
			if (tag == "color") return PropertyType::Color;
			if (tag == "vector2") return PropertyType::Vec2;
			if (tag == "vector3") return PropertyType::Vec3;
			if (tag == "vector4") return PropertyType::Vec4;
			if (tag == "vector2Int") return PropertyType::IntVec2;
			if (tag == "vector3Int") return PropertyType::IntVec3;
			if (tag == "vector4Int") return PropertyType::IntVec4;
			// Asset slots (texture, audio, material, mesh, ...) hold a GUID that only steps.
			if (tag == "texture" || tag == "audio" || tag == "material" || tag == "mesh" || tag == "scene"
				|| tag == "animationclip" || tag == "animatorcontroller" || tag.starts_with("dataasset")) {
				return PropertyType::AssetRef;
			}
			return PropertyType::None;
		}

		// The bound instance itself: a hot reload or re-creation gives the script a new handle, which needs a rebind.
		bool HasScriptHandle(Scene& scene, EntityHandle entity, uint32_t handle) {
			auto& registry = scene.GetRegistry();
			if (!registry.valid(entity)) return false;
			const ScriptComponent* scripts = registry.try_get<ScriptComponent>(entity);
			if (!scripts) return false;
			for (const ScriptInstance& script : scripts->Scripts) {
				if (script.HasManagedInstance() && script.GetGCHandle() == handle) return true;
			}
			return false;
		}

		std::string_view ShortClassName(std::string_view name) {
			const size_t cut = name.find_last_of(".+");
			return cut == std::string_view::npos ? name : name.substr(cut + 1);
		}

		// Text of the field as C# formats it (InvariantCulture, "x,y" vectors); empty when the field is not visible.
		bool ReadScriptFieldText(uint32_t handle, const std::string& field, std::string& outType, std::string& outValue) {
			const auto& callbacks = ScriptEngine::GetCallbacks();
			if (!callbacks.GetScriptFields) return false;
			const char* json = callbacks.GetScriptFields(static_cast<int32_t>(handle));
			if (!json) return false;
			Json::Value root;
			if (!Json::TryParse(json, root) || !root.IsArray()) return false;
			for (const Json::Value& entry : root.GetArray()) {
				const Json::Value* name = entry.FindMember("name");
				if (!name || name->AsStringOr() != field) continue;
				const Json::Value* type = entry.FindMember("type");
				const Json::Value* value = entry.FindMember("value");
				outType = type ? type->AsStringOr() : std::string{};
				outValue = value ? value->AsStringOr() : std::string{};
				return true;
			}
			return false;
		}
	}

	AnimationPropertyPath ParseAnimationProperty(std::string_view property) {
		AnimationPropertyPath path;
		const size_t dot = property.rfind('.');
		if (dot != std::string_view::npos) {
			const int channel = ChannelFromSuffix(property.substr(dot + 1));
			if (channel >= 0) {
				path.Base = std::string(property.substr(0, dot));
				path.Channel = channel;
				return path;
			}
		}
		path.Base = std::string(property);
		return path;
	}

	const char* AnimationChannelSuffix(PropertyType type, int channel) {
		static const char* k_Xyzw[] = { "x", "y", "z", "w" };
		static const char* k_Rgba[] = { "r", "g", "b", "a" };
		if (channel < 0 || channel > 3) return "";
		return type == PropertyType::Color ? k_Rgba[channel] : k_Xyzw[channel];
	}

	int AnimationChannelCount(PropertyType type) {
		switch (type) {
		case PropertyType::Vec2: case PropertyType::IntVec2: return 2;
		case PropertyType::Vec3: case PropertyType::IntVec3: return 3;
		case PropertyType::Vec4: case PropertyType::IntVec4: case PropertyType::Color: return 4;
		default: return IsCurveAnimatable(type) ? 1 : 0;
		}
	}

	bool IsCurveAnimatable(PropertyType type) {
		switch (type) {
		case PropertyType::Bool:
		case PropertyType::Int8: case PropertyType::Int16: case PropertyType::Int32: case PropertyType::Int64:
		case PropertyType::UInt8: case PropertyType::UInt16: case PropertyType::UInt32: case PropertyType::UInt64:
		case PropertyType::Float: case PropertyType::Double:
		case PropertyType::Vec2: case PropertyType::Vec3: case PropertyType::Vec4:
		case PropertyType::IntVec2: case PropertyType::IntVec3: case PropertyType::IntVec4:
		case PropertyType::Color:
			return true;
		default:
			return false;
		}
	}

	float ReadAnimationChannel(const PropertyValue& value, int channel) {
		switch (value.Type) {
		case PropertyType::Bool: return value.BoolValue ? 1.0f : 0.0f;
		case PropertyType::Int8: case PropertyType::Int16: case PropertyType::Int32: case PropertyType::Int64:
		case PropertyType::Enum:
			return static_cast<float>(value.IntValue);
		case PropertyType::UInt8: case PropertyType::UInt16: case PropertyType::UInt32: case PropertyType::UInt64:
			return static_cast<float>(value.UIntValue);
		case PropertyType::Float: case PropertyType::Double: return static_cast<float>(value.FloatValue);
		case PropertyType::Vec2: case PropertyType::Vec3: case PropertyType::Vec4: case PropertyType::Color:
			return value.FloatVec[static_cast<size_t>(std::clamp(channel, 0, 3))];
		case PropertyType::IntVec2: case PropertyType::IntVec3: case PropertyType::IntVec4:
			return static_cast<float>(value.IntVec[static_cast<size_t>(std::clamp(channel, 0, 3))]);
		default: return 0.0f;
		}
	}

	void WriteAnimationChannel(PropertyValue& value, int channel, float channelValue) {
		switch (value.Type) {
		case PropertyType::Bool: value.BoolValue = channelValue >= 0.5f; break;
		case PropertyType::Int8: case PropertyType::Int16: case PropertyType::Int32: case PropertyType::Int64:
		case PropertyType::Enum:
			value.IntValue = static_cast<int64_t>(std::lround(channelValue));
			break;
		case PropertyType::UInt8: case PropertyType::UInt16: case PropertyType::UInt32: case PropertyType::UInt64:
			value.UIntValue = static_cast<uint64_t>(std::max<long>(std::lround(channelValue), 0));
			break;
		case PropertyType::Float: case PropertyType::Double: value.FloatValue = channelValue; break;
		case PropertyType::Vec2: case PropertyType::Vec3: case PropertyType::Vec4: case PropertyType::Color:
			value.FloatVec[static_cast<size_t>(std::clamp(channel, 0, 3))] = channelValue;
			break;
		case PropertyType::IntVec2: case PropertyType::IntVec3: case PropertyType::IntVec4:
			value.IntVec[static_cast<size_t>(std::clamp(channel, 0, 3))] = static_cast<int32_t>(std::lround(channelValue));
			break;
		default: break;
		}
	}

	bool ValidateAnimationRotation(const AnimationRotationBinding& binding, RotationProperty representation,
		PropertyType type, std::string& error) {
		if (representation == RotationProperty::None || (representation == RotationProperty::Quaternion && type != PropertyType::Vec4)
			|| (representation == RotationProperty::EulerDegrees && type != PropertyType::Float
				&& type != PropertyType::Double && type != PropertyType::Vec3)) {
			error = "rotation metadata requires Euler Float/Double/Vec3 or quaternion Vec4";
			return false;
		}
		const AnimationCurve* timeline = nullptr;
		const int channels = AnimationChannelCount(type);
		for (int channel = 0; channel < channels; ++channel) {
			const AnimationTrack* track = binding.Tracks[static_cast<size_t>(channel)];
			if (!track) {
				if (representation != RotationProperty::Quaternion && binding.Mode != RotationInterpolation::Quaternion) continue;
				error = "Quaternion mode requires every rotation channel (Euler xyz or quaternion xyzw)";
				return false;
			}
			if (track->IsDiscrete() || track->Curve.Empty()) {
				error = "rotation channels require numeric keys";
				return false;
			}
			const RotationInterpolation mode = representation == RotationProperty::Quaternion
				&& track->RotationMode == RotationInterpolation::EulerMultiTurn ? RotationInterpolation::Quaternion : track->RotationMode;
			if (mode != binding.Mode || (representation == RotationProperty::Quaternion && mode != RotationInterpolation::Quaternion)) {
				error = "rotation channels must use the same mode; quaternion properties require Quaternion";
				return false;
			}
			if (binding.Mode != RotationInterpolation::Quaternion) continue;
			const auto& keys = track->Curve.Keys;
			if (!timeline) timeline = &track->Curve;
			if (keys.size() != timeline->Keys.size()) {
				error = "Quaternion mode requires matching channel key times and interpolation";
				return false;
			}
			for (size_t k = 0; k < keys.size(); ++k) {
				if (keys[k].Time != timeline->Keys[k].Time || keys[k].Interpolation != timeline->Keys[k].Interpolation
					|| keys[k].Interpolation == KeyInterpolation::Bezier) {
					error = "Quaternion mode requires matching Linear/Step keys; Bezier tangents are Euler-only";
					return false;
				}
			}
		}
		return true;
	}

	PropertyValue BlendAnimationRotation(const PropertyValue& from, const PropertyValue& to, float weight,
		RotationProperty representation, RotationInterpolation mode) {
		if (representation == RotationProperty::Quaternion || mode == RotationInterpolation::Quaternion) {
			const glm::quat a = RotationQuaternion(from, representation);
			glm::quat b = RotationQuaternion(to, representation);
			if (glm::dot(a, b) < 0.0f) b = -b;
			return QuaternionValue(glm::normalize(glm::slerp(a, b, weight)), from, representation);
		}
		PropertyValue value = from;
		for (int channel = 0; channel < AnimationChannelCount(value.Type); ++channel) {
			const float a = ReadAnimationChannel(from, channel);
			float delta = ReadAnimationChannel(to, channel) - a;
			if (mode == RotationInterpolation::ShortestAngle) delta = std::remainder(delta, 360.0f);
			WriteAnimationChannel(value, channel, a + weight * delta);
		}
		return value;
	}

	PropertyValue EvaluateAnimationRotation(const AnimationRotationBinding& binding, RotationProperty representation,
		const PropertyValue& base, float time) {
		PropertyValue value = base;
		if (binding.Mode != RotationInterpolation::Quaternion && representation != RotationProperty::Quaternion) {
			for (int channel = 0; channel < AnimationChannelCount(base.Type); ++channel) {
				const AnimationTrack* track = binding.Tracks[static_cast<size_t>(channel)];
				if (track) WriteAnimationChannel(value, channel, track->Curve.Evaluate(time, binding.Mode));
			}
			return value;
		}
		const AnimationCurve* timeline = nullptr;
		for (const AnimationTrack* track : binding.Tracks) {
			if (track) { timeline = &track->Curve; break; }
		}
		if (!timeline || timeline->Empty()) return value;
		const auto& keys = timeline->Keys;
		const auto next = std::upper_bound(keys.begin(), keys.end(), time,
			[](float t, const Keyframe& key) { return t < key.Time; });
		const size_t end = next == keys.end() ? keys.size() - 1 : static_cast<size_t>(next - keys.begin());
		const size_t start = next == keys.begin() || next == keys.end() ? end : end - 1;
		PropertyValue to = base;
		for (int channel = 0; channel < AnimationChannelCount(base.Type); ++channel) {
			const AnimationTrack* track = binding.Tracks[static_cast<size_t>(channel)];
			if (!track) continue;
			WriteAnimationChannel(value, channel, track->Curve.Keys[start].Value);
			WriteAnimationChannel(to, channel, track->Curve.Keys[end].Value);
		}
		const float span = keys[end].Time - keys[start].Time;
		const float weight = span > 0.0f && keys[start].Interpolation != KeyInterpolation::Step
			? std::clamp((time - keys[start].Time) / span, 0.0f, 1.0f) : 0.0f;
		return BlendAnimationRotation(value, to, weight, representation, RotationInterpolation::Quaternion);
	}

	static Entity ResolvePathImpl(Entity root, std::string_view path, Detail::AnimationBindingIndex* index) {
		Entity current = root;
		while (!path.empty() && current.IsValid()) {
			const size_t slash = path.find('/');
			const std::string_view name = path.substr(0, slash);
			path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash + 1);
			if (name.empty()) continue;

			Entity next = Entity::Null;
			Scene* scene = current.GetScene();
			const auto children = current.GetChildren();
			// Don't build a whole name table to resolve a couple of tracks near the start of a wide parent.
			auto* siblings = index && scene && children.size() >= 16 ? &index->Children[current.GetHandle()] : nullptr;
			if (siblings && siblings->Scanned >= children.size()) {
				auto& names = siblings->Names;
				if (!siblings->Indexed) {
					siblings->Indexed = true;
					names.reserve(children.size());
					for (EntityHandle child : children) {
						if (const auto* named = scene->GetRegistry().try_get<NameComponent>(child))
							names.try_emplace(named->Name, child); // First matching sibling wins.
					}
				}
				const auto found = names.find(std::string(name));
				if (found == names.end()) return Entity::Null;
				current = scene->GetEntity(found->second);
				continue;
			}
			size_t scanned = 0;
			for (EntityHandle child : children) {
				++scanned;
				const NameComponent* childName = scene ? scene->GetRegistry().try_get<NameComponent>(child) : nullptr;
				if (childName && childName->Name == name) {
					next = scene->GetEntity(child);
					break;
				}
			}
			if (siblings) siblings->Scanned += scanned;
			current = next;
		}
		return current;
	}

	Entity ResolveAnimationPath(Entity root, std::string_view path) {
		return ResolvePathImpl(root, path, nullptr);
	}

	bool AnimationScriptClassMatches(std::string_view stored, std::string_view requested) {
		if (stored == requested) return true;
		if (stored.starts_with("type:")) stored.remove_prefix(5);
		if (requested.starts_with("type:")) requested.remove_prefix(5);
		if (stored.empty() || requested.empty()) return false;
		if (stored == requested) return true;
		const bool storedQualified = stored.find_first_of(".+") != std::string_view::npos;
		const bool requestedQualified = requested.find_first_of(".+") != std::string_view::npos;
		if (storedQualified == requestedQualified) return false;
		return storedQualified ? ShortClassName(stored) == requested : ShortClassName(requested) == stored;
	}

	const ScriptInstance* FindAnimationScript(Scene& scene, EntityHandle entity, std::string_view className, bool* outAttached) {
		if (outAttached) *outAttached = false;
		auto& registry = scene.GetRegistry();
		if (!registry.valid(entity)) return nullptr;
		const ScriptComponent* scripts = registry.try_get<ScriptComponent>(entity);
		if (!scripts) return nullptr;
		for (const ScriptInstance& script : scripts->Scripts) {
			if (!CanBeManagedScript(script.GetType()) || !AnimationScriptClassMatches(script.GetClassName(), className)) continue;
			if (outAttached) *outAttached = true;
			if (script.HasManagedInstance()) return &script;
		}
		return nullptr;
	}

	Entity Detail::AnimationBindingIndex::ResolvePath(Entity root, std::string_view path) {
		return ResolvePathImpl(root, path, this);
	}

	std::string MakeAnimationPath(Entity root, Entity target) {
		std::vector<std::string> names;
		Entity current = target;
		while (current.IsValid() && !(current == root)) {
			names.push_back(current.GetName());
			current = current.GetParent();
		}
		if (!(current == root)) return {};
		std::string path;
		for (auto it = names.rbegin(); it != names.rend(); ++it) {
			if (!path.empty()) path += '/';
			path += *it;
		}
		return path;
	}

	namespace {
		enum class PathMatch : uint8_t { One, None, Several };

		// Follows the first match like ResolvePathImpl, but looks at every sibling.
		PathMatch MatchAnimationPath(Entity root, std::string_view path) {
			PathMatch result = PathMatch::One;
			Entity current = root;
			while (!path.empty()) {
				const size_t slash = path.find('/');
				const std::string_view name = path.substr(0, slash);
				path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash + 1);
				if (name.empty()) continue;
				Scene* scene = current.GetScene();
				EntityHandle found = entt::null;
				for (EntityHandle child : current.GetChildren()) {
					const auto* named = scene->GetRegistry().try_get<NameComponent>(child);
					if (!named || named->Name != name) continue;
					if (found == entt::null) found = child;
					else { result = PathMatch::Several; break; }
				}
				if (found == entt::null) return PathMatch::None;
				current = scene->GetEntity(found);
			}
			return result;
		}
	}

	std::string AnimationPathProblem::Describe() const {
		if (!Ambiguous) return Source + " animates '" + Path + "', but no child entity has that path";
		return Source + " animates '" + Path + "', but several siblings share that name; only the first one moves. Give them different names";
	}

	std::vector<AnimationPathProblem> FindAnimationPathProblems(Entity entity) {
		std::vector<AnimationPathProblem> problems;
		if (!entity.IsValid() || !entity.HasComponent<AnimatorComponent>()) return problems;
		const auto& animator = entity.GetComponent<AnimatorComponent>();
		std::unordered_map<std::string, PathMatch> matches;
		const auto check = [&](const std::string& path, const std::string& source) {
			if (path.empty()) return;
			auto [it, fresh] = matches.try_emplace(path, PathMatch::One);
			if (fresh) it->second = MatchAnimationPath(entity, path);
			if (it->second == PathMatch::One) return;
			AnimationPathProblem problem{ path, source, it->second == PathMatch::Several };
			if (std::find(problems.begin(), problems.end(), problem) == problems.end()) problems.push_back(std::move(problem));
		};
		std::unordered_set<uint64_t> seen;
		const auto checkClip = [&](uint64_t guid) {
			if (guid == 0 || !seen.insert(guid).second) return;
			const auto clip = AnimationClipLibrary::Get(guid);
			if (!clip) return;
			const std::string file = AssetRegistry::ResolvePath(guid);
			const std::string source = "Clip " + (file.empty() ? std::to_string(guid) : "'" + Path::ToUtf8(Path::FromUtf8(file).stem()) + "'");
			for (const AnimationTrack& track : clip->Tracks) check(track.Path, source);
		};
		const auto checkGraph = [&](const AnimatorGraph& graph) {
			for (const AnimatorState& state : graph.States) {
				if (!state.UsesBlendTree) {
					if (state.ModelClip.empty()) checkClip(state.Clip);
					continue;
				}
				for (const AnimatorBlendMotion& motion : state.BlendTree.Motions)
					if (motion.ModelClip.empty()) checkClip(motion.Clip);
			}
		};
		if (animator.Controller == 0) checkClip(animator.Clip);
		else if (const auto controller = AnimatorControllerLibrary::Get(animator.Controller)) {
			checkGraph(*controller);
			for (const AnimatorLayer& layer : controller->Layers) {
				checkGraph(layer);
				for (const std::string& path : layer.Mask.Paths) check(path, "Layer '" + layer.Name + "'");
			}
		}
		return problems;
	}

	const PropertyDescriptor* AnimationTargetSet::FindDescriptor(const ComponentInfo& info, std::string_view name) {
		for (const PropertyDescriptor& d : info.properties) {
			if (EqualsIgnoreCase(d.Name, name)) return &d;
		}
		return nullptr;
	}

	int AnimationTargetSet::Resolve(Scene& scene, Entity root, const AnimationTrack& track, int& outChannel, std::string& outError) {
		return Resolve(scene, root, track, outChannel, outError, nullptr);
	}

	int AnimationTargetSet::Resolve(Scene& scene, Entity root, const AnimationTrack& track, int& outChannel, std::string& outError,
		Detail::AnimationBindingIndex* index, Detail::AnimationScriptWait* outWait, EntityHandle* outEntity) {
		AnimationPropertyPath path = ParseAnimationProperty(track.Property);
		outChannel = path.Channel;
		if (outWait) *outWait = Detail::AnimationScriptWait::None;

		Entity entity = ResolvePathImpl(root, track.Path, index);
		if (!entity.IsValid()) {
			outError = "no child entity '" + track.Path + "'";
			return -1;
		}
		const EntityHandle handle = entity.GetHandle();
		if (outEntity) *outEntity = handle;
		const ComponentInfo* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName(track.Component);
		// An exact nested scalar name wins over interpreting its last segment as a vector channel.
		if (info && FindDescriptor(*info, track.Property)) { path.Base = track.Property; path.Channel = -1; outChannel = -1; }

		const auto generation = SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration();
		const auto matches = [&](size_t i) {
			const auto& target = m_Targets[i];
			return target.RegistryGeneration == generation && target.EntityId == handle
				&& target.Component == track.Component && EqualsIgnoreCase(target.Property, path.Base);
		};
		if (index) {
			const auto [first, last] = index->Targets.equal_range(handle);
			for (auto it = first; it != last; ++it)
				if (matches(it->second)) return static_cast<int>(it->second);
		}
		else {
			for (size_t i = 0; i < m_Targets.size(); ++i)
				if (matches(i)) return static_cast<int>(i);
		}

		AnimationTarget target;
		target.RegistryGeneration = generation;
		target.EntityId = handle;
		target.Component = track.Component;
		target.Property = path.Base;

		if (info) {
			if (!info->has || !info->has(entity)) {
				outError = "entity has no " + track.Component;
				return -1;
			}
			const PropertyDescriptor* descriptor = FindDescriptor(*info, path.Base);
			if (!descriptor || !descriptor->Get || !descriptor->Set) {
				outError = track.Component + " has no animatable property '" + path.Base + "'";
				return -1;
			}
			target.TargetKind = AnimationTarget::Kind::Property;
			target.Info = info;
			target.Descriptor = descriptor;
			target.IsTransform = track.Component == "Transform2D" || track.Component == "Transform3D" || track.Component == "RectTransform2D";
			target.IsUI = scene.GetRegistry().all_of<RectTransform2DComponent>(handle);
		}
		else {
			bool attached = false;
			const ScriptInstance* script = FindAnimationScript(scene, handle, track.Component, &attached);
			if (!script) {
				if (outWait) *outWait = attached ? Detail::AnimationScriptWait::Instance : Detail::AnimationScriptWait::Attach;
				outError = attached ? "C# script '" + track.Component + "' has no instance yet"
					: "no component or C# script '" + track.Component + "'";
				return -1;
			}
			std::string tag, text;
			if (!ReadScriptFieldText(script->GetGCHandle(), path.Base, tag, text)) {
				outError = track.Component + " has no visible field '" + path.Base + "'";
				return -1;
			}
			target.TargetKind = AnimationTarget::Kind::ScriptField;
			target.ScriptClass = track.Component;
			target.ScriptHandle = script->GetGCHandle();
			target.ScriptType = ScriptTagToType(tag);
			if (target.ScriptType == PropertyType::None) {
				outError = "field '" + path.Base + "' of type '" + tag + "' cannot be animated";
				return -1;
			}
			target.Cached = PropertyValue::FromString(target.ScriptType, text);
			target.Cached.Type = target.ScriptType;
			target.HasCached = true;
		}

		if (index) index->Targets.emplace(handle, m_Targets.size());
		m_Targets.push_back(std::move(target));
		return static_cast<int>(m_Targets.size()) - 1;
	}

	int AnimationTargetSet::Add(const AnimationTarget& target) {
		m_Targets.push_back(target);
		return static_cast<int>(m_Targets.size()) - 1;
	}

	PropertyType AnimationTargetSet::GetType(int target) const {
		if (target < 0 || target >= static_cast<int>(m_Targets.size())) return PropertyType::None;
		const AnimationTarget& t = m_Targets[static_cast<size_t>(target)];
		if (t.RegistryGeneration != SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration()) return PropertyType::None;
		return t.TargetKind == AnimationTarget::Kind::Property ? t.Descriptor->Type : t.ScriptType;
	}

	RotationProperty AnimationTargetSet::GetRotation(int target) const {
		if (target < 0 || target >= static_cast<int>(m_Targets.size())) return RotationProperty::None;
		const AnimationTarget& t = m_Targets[static_cast<size_t>(target)];
		if (t.RegistryGeneration != SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration()) return RotationProperty::None;
		return t.Descriptor ? t.Descriptor->Metadata.Rotation : RotationProperty::None;
	}

	bool AnimationTargetSet::Read(Scene& scene, int target, PropertyValue& outValue) {
		if (target < 0 || target >= static_cast<int>(m_Targets.size())) return false;
		AnimationTarget& t = m_Targets[static_cast<size_t>(target)];
		if (t.RegistryGeneration != SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration()) return false;
		if (!scene.GetRegistry().valid(t.EntityId)) return false;
		if (t.TargetKind == AnimationTarget::Kind::ScriptField) {
			if (!HasScriptHandle(scene, t.EntityId, t.ScriptHandle)) return false;
			std::string tag, text;
			if (!ReadScriptFieldText(t.ScriptHandle, t.Property, tag, text) || ScriptTagToType(tag) != t.ScriptType) return false;
			t.Cached = PropertyValue::FromString(t.ScriptType, text);
			t.HasCached = true;
			outValue = t.Cached;
			return true;
		}
		Entity entity = scene.GetEntity(t.EntityId);
		if (!t.Info->has(entity)) return false;
		outValue = t.Descriptor->Get(entity);
		return true;
	}

	bool AnimationTargetSet::Write(Scene& scene, int target, const PropertyValue& value) {
		if (target < 0 || target >= static_cast<int>(m_Targets.size())) return false;
		AnimationTarget& t = m_Targets[static_cast<size_t>(target)];
		if (t.RegistryGeneration != SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration()) return false;
		auto& registry = scene.GetRegistry();
		if (!registry.valid(t.EntityId)) return false;

		if (t.TargetKind == AnimationTarget::Kind::ScriptField) {
			if (!HasScriptHandle(scene, t.EntityId, t.ScriptHandle)) return false;
			const auto& callbacks = ScriptEngine::GetCallbacks();
			if (!callbacks.SetScriptField) return false;
			callbacks.SetScriptField(static_cast<int32_t>(t.ScriptHandle), t.Property.c_str(), value.ToString().c_str());
			t.Cached = value;
			t.HasCached = true;
			return true;
		}

		Entity entity = scene.GetEntity(t.EntityId);
		if (!t.Info->has(entity)) return false;
		t.Descriptor->Set(entity, value);
		if (t.IsTransform) scene.MarkTransformDirty(t.EntityId);
		if (t.IsUI) scene.MarkUIDirty();
		return true;
	}

}
