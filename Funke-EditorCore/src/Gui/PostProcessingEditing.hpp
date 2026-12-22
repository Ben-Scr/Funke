#pragma once
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Scene/ComponentInfo.hpp"

namespace Funke::PostProcessingEditing {
	using PP = PostProcessing2DComponent;
	enum class Action { Add, Toggle, Up, Down, Remove };

	inline bool CanApply(Action action, size_t i, size_t count) {
		if (action == Action::Add) return count < PP::MaxCustomEffects;
		if (i >= count) return false;
		if (action == Action::Up) return i > 0;
		if (action == Action::Down) return i + 1 < count;
		return true;
	}

	inline void Apply(PP& pp, Action action, size_t i = 0) {
		const auto count = pp.EffectCount();
		if (!CanApply(action, i, count)) return;
		// Older scenes can have material IDs beyond CustomCount.
		pp.CustomCount = static_cast<uint32_t>(count);
		auto swapEffects = [&](size_t a, size_t b) {
			std::swap(pp.CustomEffects[a], pp.CustomEffects[b]);
			if (((pp.DisabledEffects >> a) ^ (pp.DisabledEffects >> b)) & 1u)
				pp.DisabledEffects ^= (1u << a) | (1u << b);
		};
		switch (action) {
		case Action::Add:
			pp.CustomEffects[pp.CustomCount++] = 0;
			pp.DisabledEffects &= ~(1u << count);
			break;
		case Action::Toggle: pp.DisabledEffects ^= 1u << i; break;
		case Action::Up: swapEffects(i, i - 1); break;
		case Action::Down: swapEffects(i, i + 1); break;
		case Action::Remove:
			for (size_t j = i + 1; j < count; ++j) swapEffects(j - 1, j);
			pp.CustomEffects[--pp.CustomCount] = 0;
			pp.DisabledEffects &= ~(1u << pp.CustomCount);
			break;
		}
	}

	inline bool Valid(uint64_t id) {
		if (!id) return true;
		const auto* material = MaterialLibrary::Get(id);
		const auto* shader = material ? CustomShaderLibrary::GetDescription(material->Shader) : nullptr;
		return shader && shader->Target == ShaderTarget::PostProcess;
	}

	inline PropertyDescriptor MaterialSlot(size_t i) {
		PropertyDescriptor asset;
		asset.Name = "Custom_" + std::to_string(i);
		asset.DisplayName = "Effect " + std::to_string(i + 1);
		asset.Type = PropertyType::AssetRef;
		asset.Metadata.AssetKindFilter = AssetKind::Material;
		asset.Get = [i](const Entity& e) {
			PropertyValue value;
			value.Type = PropertyType::AssetRef;
			value.UIntValue = e.GetComponent<PP>().CustomEffects[i];
			return value;
		};
		asset.Set = [i](Entity& e, const PropertyValue& value) {
			MaterialLibrary::Invalidate(value.UIntValue);
			e.GetComponent<PP>().CustomEffects[i] = value.UIntValue;
		};
		return asset;
	}
}
