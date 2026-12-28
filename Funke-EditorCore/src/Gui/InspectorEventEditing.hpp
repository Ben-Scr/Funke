#pragma once
#include "Components/UI/InspectorEventBinding.hpp"
#include "Serialization/JsonId.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptComponent.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace Funke::EventEditing {
	inline bool EventListsEqual(const InspectorEventList& a, const InspectorEventList& b) {
		if (a.Bindings.size() != b.Bindings.size()) return false;
		for (std::size_t i = 0; i < a.Bindings.size(); ++i) {
			const auto& x = a.Bindings[i];
			const auto& y = b.Bindings[i];
			if (x.TargetEntityUUID != y.TargetEntityUUID) return false;
			if (x.ScriptClassName  != y.ScriptClassName)  return false;
			if (x.MethodName       != y.MethodName)       return false;
			if (x.Enabled          != y.Enabled)          return false;
			if (x.ArgumentKind     != y.ArgumentKind)     return false;
			if (x.ArgumentValue    != y.ArgumentValue)    return false;
		}
		return true;
	}

	inline std::vector<std::string> CollectTargetScriptClasses(const Scene& scene, EntityHandle target) {
		std::vector<std::string> out;
		if (target == entt::null) return out;
		ScriptComponent* sc = nullptr;
		if (!const_cast<Scene&>(scene).TryGetComponent<ScriptComponent>(target, sc) || sc == nullptr) {
			return out;
		}
		out.reserve(sc->Scripts.size() + sc->ManagedComponents.size());
		for (const ScriptInstance& s : sc->Scripts) {
			if (s.GetClassName().empty()) continue;
			if (std::find(out.begin(), out.end(), s.GetClassName()) == out.end()) {
				out.push_back(s.GetClassName());
			}
		}
		for (const std::string& className : sc->ManagedComponents) {
			if (className.empty()) continue;
			if (std::find(out.begin(), out.end(), className) == out.end()) {
				out.push_back(className);
			}
		}
		return out;
	}

	inline EntityHandle ResolveRowTarget(const Scene& scene, EntityHandle ownerEntity, uint64_t uuid) {
		if (uuid == 0) return ownerEntity;
		EntityHandle resolved = entt::null;
		const_cast<Scene&>(scene).TryResolveEntityRef(uuid, resolved);
		return resolved;
	}

	struct MethodEntry {
		std::string Name;
		InspectorEventArgKind Kind = InspectorEventArgKind::Void;
	};

	inline std::vector<MethodEntry> ParseMethodEntries(const std::vector<std::string>& raw) {
		std::vector<MethodEntry> out;
		out.reserve(raw.size());
		for (const std::string& entry : raw) {
			const std::size_t sep = entry.find_last_of(':');
			MethodEntry me;
			if (sep == std::string::npos) {
				me.Name = entry;
				me.Kind = InspectorEventArgKind::Void;
			}
			else {
				me.Name = entry.substr(0, sep);
				int parsed = 0;
				try { parsed = std::stoi(entry.substr(sep + 1)); } catch (...) { parsed = 0; }
				if (parsed < 0 || parsed > static_cast<int>(InspectorEventArgKind::EntityRef)) {
					parsed = 0;
				}
				me.Kind = static_cast<InspectorEventArgKind>(parsed);
			}
			out.push_back(std::move(me));
		}
		return out;
	}

	inline const char* ArgKindLabel(InspectorEventArgKind k) {
		switch (k) {
			case InspectorEventArgKind::Void:      return "void";
			case InspectorEventArgKind::Bool:      return "bool";
			case InspectorEventArgKind::Int:       return "int";
			case InspectorEventArgKind::Float:     return "float";
			case InspectorEventArgKind::Double:    return "double";
			case InspectorEventArgKind::String:    return "string";
			case InspectorEventArgKind::Vec2:      return "Vector2";
			case InspectorEventArgKind::Color:     return "Color";
			case InspectorEventArgKind::EntityRef: return "Entity";
		}
		return "?";
	}

	inline float DecodeFloat(const std::string& s, float fallback = 0.0f) {
		if (s.empty()) return fallback;
		try { return std::stof(s); } catch (...) { return fallback; }
	}
	inline int DecodeInt(const std::string& s, int fallback = 0) {
		if (s.empty()) return fallback;
		try { return std::stoi(s); } catch (...) { return fallback; }
	}
	inline double DecodeDouble(const std::string& s, double fallback = 0.0) {
		if (s.empty()) return fallback;
		try { return std::stod(s); } catch (...) { return fallback; }
	}
	inline uint64_t DecodeUInt64(const std::string& s, uint64_t fallback = 0) {
		if (s.empty()) return fallback;
		return Json::ParseDecimalId(s).value_or(fallback);
	}
	inline std::array<float, 2> DecodeVec2(const std::string& s) {
		std::array<float, 2> out{ 0.0f, 0.0f };
		const std::size_t sep = s.find(',');
		if (sep == std::string::npos) return out;
		out[0] = DecodeFloat(s.substr(0, sep));
		out[1] = DecodeFloat(s.substr(sep + 1));
		return out;
	}
	inline std::array<float, 4> DecodeColor(const std::string& s) {
		std::array<float, 4> out{ 1.0f, 1.0f, 1.0f, 1.0f };
		std::size_t start = 0;
		std::size_t channel = 0;
		while (channel < 4 && start <= s.size()) {
			const std::size_t sep = s.find(',', start);
			const std::string slice = (sep == std::string::npos)
				? s.substr(start) : s.substr(start, sep - start);
			out[channel++] = DecodeFloat(slice, 1.0f);
			if (sep == std::string::npos) break;
			start = sep + 1;
		}
		return out;
	}

	inline void SelectClass(InspectorEventBinding& binding, const std::string& name) {
		binding.ScriptClassName = name;
		binding.MethodName.clear();
		binding.ArgumentKind = InspectorEventArgKind::Void;
		binding.ArgumentValue.clear();
	}

	inline void SelectMethod(InspectorEventBinding& binding, const MethodEntry& method) {
		binding.MethodName = method.Name;
		if (binding.ArgumentKind != method.Kind) binding.ArgumentValue.clear();
		binding.ArgumentKind = method.Kind;
	}
}
