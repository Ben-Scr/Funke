#pragma once
#include "Core/Export.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Scene/ComponentInfo.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Funke {

	// One field of a C# IComponent struct inside its raw component bytes, as described by the managed field defs
	// (wire type tag such as "float"/"vector2"/"enum", plus offset and size). Values use the same text format as
	// the script-field wire ("1.5", "true", "1,2" for vectors, the integer for enums).
	struct StructFieldSlot {
		std::string_view Type;
		uint32_t Offset = 0;
		uint32_t Size = 0;
	};

	// Empty when the type is not a plain value or the slot does not fit in the bytes.
	FUNKE_API std::optional<std::string> ReadStructField(const uint8_t* bytes, std::size_t byteCount, const StructFieldSlot& slot);
	FUNKE_API bool WriteStructField(uint8_t* bytes, std::size_t byteCount, const StructFieldSlot& slot, std::string_view value);
	FUNKE_API bool WriteStructFieldByName(uint8_t* bytes, std::size_t byteCount, std::string_view currentFieldDefs,
		std::string_view fieldName, std::string_view expectedType, std::string_view value);

	FUNKE_API bool IsSupportedStructField(std::size_t byteCount, const StructFieldSlot& slot);
	FUNKE_API std::vector<PropertyDescriptor> BuildDynamicFieldProperties(uint32_t typeId, uint32_t byteCount, std::string_view fieldDefs);

	// Editor transactions for a C# IComponent, from the managed "layout:" description (StructFieldLayout.Describe).
	// Version fingerprints the full byte layout, so a snapshot never lands in a reordered or retyped struct;
	// an empty or "unrestorable:" layout leaves Version 0 and explains why in Unsupported.
	FUNKE_API ComponentRestoreContract DynamicRestoreContract(uint32_t byteCount, std::string_view layout);
}
