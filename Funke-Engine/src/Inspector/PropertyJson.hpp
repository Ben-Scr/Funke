#pragma once
#include "Core/Export.hpp"
#include "Inspector/PropertyValue.hpp"
#include "Serialization/Json.hpp"

namespace Funke { struct PropertyDescriptor; }

namespace Funke::PropertyJson {
	// Collections need their declared item schema, including the fields of object-list rows.
	FUNKE_API bool IsSupported(const PropertyDescriptor& field);
	FUNKE_API bool Encode(const PropertyDescriptor& field, const PropertyValue& value, Json::Value& out, std::string& error);
	FUNKE_API bool Decode(const PropertyDescriptor& field, const Json::Value& value, PropertyValue& out, std::string& error);


	FUNKE_API bool IsSupported(PropertyType type);
	FUNKE_API bool Encode(const PropertyValue& value, Json::Value& out, std::string& error);
	FUNKE_API bool Decode(PropertyType type, const Json::Value& value, PropertyValue& out, std::string& error);

}
