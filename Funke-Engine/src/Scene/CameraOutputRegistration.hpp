#pragma once
#include "Components/Graphics/CameraOutput.hpp"
#include "Scene/BuiltInComponentRegistrationShared.hpp"

namespace Funke::BuiltInComponentRegistrationInternal {
	template<class Camera>
	void AddCameraOutputProperties(ComponentInfo& info) {
		auto add = [&]<class Field>(const char* name, const char* label, Field CameraOutput::* member, PropertyMetadata meta = {}) {
			info.properties.push_back(Properties::MakeWith<Field>(name, label,
				[member](const Entity& e) { return e.GetComponent<Camera>().Output.*member; },
				[member](Entity& e, Field value) { e.GetComponent<Camera>().Output.*member = value; }, meta));
		};
		add("RenderTarget", "Render Target", &CameraOutput::Target,
			Properties::Meta::Tooltip("Automatic uses the main camera until a camera selects Screen or Texture. Explicit views render in ascending order."));
		add("RenderOrder", "Render Order", &CameraOutput::Order, Properties::Meta::Clamp(-32768, 32767));
		add("ClearMode", "Clear Mode", &CameraOutput::Clear);
		const auto unit = Properties::Meta::Clamp(0, 1, 0.01f);
		add("ViewportX", "Viewport X", &CameraOutput::X, unit);
		add("ViewportY", "Viewport Y", &CameraOutput::Y, unit);
		add("ViewportWidth", "Viewport Width", &CameraOutput::Width, unit);
		add("ViewportHeight", "Viewport Height", &CameraOutput::Height, unit);
	}

	inline void WriteCameraOutput(Json::Value& camera, const CameraOutput& output) {
		if (output == CameraOutput{}) return;
		auto value = Json::Value::MakeObject();
		value.AddMember("target", Json::Value(static_cast<int>(output.Target)));
		value.AddMember("order", Json::Value(output.Order));
		value.AddMember("clear", Json::Value(static_cast<int>(output.Clear)));
		value.AddMember("x", Json::Value(output.X));
		value.AddMember("y", Json::Value(output.Y));
		value.AddMember("width", Json::Value(output.Width));
		value.AddMember("height", Json::Value(output.Height));
		camera.AddMember("output", std::move(value));
	}

	inline CameraOutput ReadCameraOutput(const Json::Value& camera) {
		const auto* value = camera.FindMember("output");
		if (!value || !value->IsObject()) return {};
		CameraOutput output;
		auto unit = [&](const char* key, float fallback) {
			const auto* part = value->FindMember(key);
			const double v = part ? part->AsDoubleOr(fallback) : fallback;
			return std::isfinite(v) ? static_cast<float>(std::clamp(v, 0.0, 1.0)) : fallback;
		};
		if (const auto* target = value->FindMember("target")) {
			const int mode = target->AsIntOr(0);
			if (mode >= 0 && mode <= 2) output.Target = static_cast<CameraTarget>(mode);
		}
		if (const auto* clear = value->FindMember("clear"))
			if (clear->AsIntOr(0) == 1) output.Clear = CameraClear::Transparent;
		if (const auto* order = value->FindMember("order")) output.Order = std::clamp(order->AsIntOr(0), -32768, 32767);
		output.X = unit("x", 0);
		output.Y = unit("y", 0);
		output.Width = unit("width", 1);
		output.Height = unit("height", 1);
		return output;
	}
}
