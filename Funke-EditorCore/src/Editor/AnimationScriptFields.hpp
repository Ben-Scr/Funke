#pragma once
#include "Editor/AnimationPreview.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/Json.hpp"
#include "Scene/Scene.hpp"

namespace Funke::AnimationScriptFields {
		struct ScriptField {
			std::string Class;
			std::string Name;
			PropertyType Type = PropertyType::None;
			std::string Value;
		};

		inline PropertyType ScriptFieldType(const std::string& tag) {
			if (tag == "float" || tag == "double") return PropertyType::Float;
			if (tag == "int" || tag == "short" || tag == "byte" || tag == "long") return PropertyType::Int32;
			if (tag == "bool") return PropertyType::Bool;
			if (tag == "color") return PropertyType::Color;
			if (tag == "vector2") return PropertyType::Vec2;
			if (tag == "vector3") return PropertyType::Vec3;
			if (tag == "vector4") return PropertyType::Vec4;
			return PropertyType::None;
		}

		inline std::vector<ScriptField> CollectScriptFields(Scene& scene, EntityHandle entity) {
			std::vector<ScriptField> out;
			const ScriptComponent* scripts = scene.GetRegistry().try_get<ScriptComponent>(entity);
			const auto& callbacks = ScriptEngine::GetCallbacks();
			if (!scripts || !callbacks.GetScriptFields) return out;
			for (const ScriptInstance& script : scripts->Scripts) {
				if (!script.HasManagedInstance()) continue;
				const char* json = callbacks.GetScriptFields(static_cast<int32_t>(script.GetGCHandle()));
				Json::Value root;
				if (!json || !Json::TryParse(json, root) || !root.IsArray()) continue;
				for (const Json::Value& field : root.GetArray()) {
					const Json::Value* name = field.FindMember("name");
					const Json::Value* type = field.FindMember("type");
					const Json::Value* value = field.FindMember("value");
					if (!name || !type) continue;
					const PropertyType propertyType = ScriptFieldType(type->AsStringOr());
					if (propertyType == PropertyType::None) continue;
					out.push_back({ script.GetClassName(), name->AsStringOr(), propertyType, value ? value->AsStringOr() : std::string{} });
				}
			}
			return out;
		}
}
