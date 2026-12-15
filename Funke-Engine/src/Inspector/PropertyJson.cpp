#include "pch.hpp"
#include "Inspector/PropertyJson.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Inspector/ScriptCollectionValue.hpp"

#include <charconv>
#include <cmath>
#include <limits>

namespace Funke::PropertyJson {

	namespace {
		int Channels(PropertyType type) {
			switch (type) {
			case PropertyType::Vec2: case PropertyType::IntVec2: return 2;
			case PropertyType::Vec3: case PropertyType::IntVec3: return 3;
			case PropertyType::Vec4: case PropertyType::IntVec4: case PropertyType::Color: return 4;
			default: return 0;
			}
		}

		bool IntegerVector(PropertyType type) {
			return type >= PropertyType::IntVec2 && type <= PropertyType::IntVec4;
		}

		template<typename T>
		bool Decimal(const Json::Value& value, T& out) {
			if (!value.IsString()) return false;
			const std::string text = value.AsStringOr();
			if (text.empty()) return false;
			const auto parsed = std::from_chars(text.data(), text.data() + text.size(), out);
			return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && std::to_string(out) == text;
		}

		bool Number(const Json::Value& value, double min, double max, bool integer, double& out) {
			if (!value.IsNumber()) return false;
			out = value.AsDoubleOr(0.0);
			return std::isfinite(out) && out >= min && out <= max && (!integer || std::floor(out) == out);
		}
	}

	bool IsSupported(PropertyType type) {
		return type != PropertyType::None && type != PropertyType::StringList && type != PropertyType::List
			&& type != PropertyType::Graph && type != PropertyType::NestedList && type != PropertyType::Dictionary;
	}

	bool Encode(const PropertyValue& value, Json::Value& out, std::string& error) {
		error.clear();
		out = Json::Value();
		if (!IsSupported(value.Type)) { error = "unsupported_field_type"; return false; }
		if (const int channels = Channels(value.Type); channels > 0) {
			out = Json::Value::MakeArray();
			for (int i = 0; i < channels; ++i) {
				if (IntegerVector(value.Type)) out.Append(value.IntVec[i]);
				else {
					if (!std::isfinite(value.FloatVec[i])) { error = "non_finite_value"; return false; }
					out.Append(static_cast<double>(value.FloatVec[i]));
				}
			}
			return true;
		}
		switch (value.Type) {
		case PropertyType::Bool: out = Json::Value(value.BoolValue); break;
		case PropertyType::Int8: case PropertyType::Int16: case PropertyType::Int32: out = Json::Value(value.IntValue); break;
		case PropertyType::UInt8: case PropertyType::UInt16: case PropertyType::UInt32: out = Json::Value(value.UIntValue); break;
		case PropertyType::Int64: case PropertyType::Enum: case PropertyType::FlagEnum: out = Json::Value(std::to_string(value.IntValue)); break;
		case PropertyType::UInt64: out = Json::Value(std::to_string(value.UIntValue)); break;
		case PropertyType::Float: case PropertyType::Double:
			if (!std::isfinite(value.FloatValue)) { error = "non_finite_value"; return false; }
			out = Json::Value(value.FloatValue); break;
		case PropertyType::String:
			if (value.StringValue.size() > 65536) { error = "value_limit_exceeded"; return false; }
			out = Json::Value(value.StringValue); break;
		default:
			out = Json::Value::MakeObject();
			out.AddMember("id", std::to_string(value.UIntValue));
			out.AddMember("kind", value.Type == PropertyType::EntityRef && value.StringValue == "prefab"
				? std::string("prefab") : std::string(ToString(value.Type)));
			if (value.Type == PropertyType::TextureRef) out.AddMember("slice", value.StringValue);
			if (value.Type == PropertyType::ComponentRef) out.AddMember("component", value.StringValue);
			break;
		}
		return true;
	}

	bool Decode(PropertyType type, const Json::Value& value, PropertyValue& out, std::string& error) {
		out = PropertyValue{};
		out.Type = type;
		error = "invalid_value";
		if (!IsSupported(type)) { error = "unsupported_field_type"; return false; }
		if (const int channels = Channels(type); channels > 0) {
			if (!value.IsArray() || value.GetArray().size() != static_cast<size_t>(channels)) return false;
			for (int i = 0; i < channels; ++i) {
				double number;
				const bool integer = IntegerVector(type);
				if (!Number(value.GetArray()[i], integer ? INT32_MIN : -std::numeric_limits<float>::max(),
					integer ? INT32_MAX : std::numeric_limits<float>::max(), integer, number)) return false;
				if (integer) out.IntVec[i] = static_cast<int32_t>(number);
				else out.FloatVec[i] = static_cast<float>(number);
			}
		}
		else if (type >= PropertyType::Int8 && type <= PropertyType::Int32) {
			const int bits = type == PropertyType::Int8 ? 8 : type == PropertyType::Int16 ? 16 : 32;
			double number;
			if (!Number(value, -std::ldexp(1.0, bits - 1), std::ldexp(1.0, bits - 1) - 1.0, true, number)) return false;
			out.IntValue = static_cast<int64_t>(number);
		}
		else if (type >= PropertyType::UInt8 && type <= PropertyType::UInt32) {
			const int bits = type == PropertyType::UInt8 ? 8 : type == PropertyType::UInt16 ? 16 : 32;
			double number;
			if (!Number(value, 0, std::ldexp(1.0, bits) - 1.0, true, number)) return false;
			out.UIntValue = static_cast<uint64_t>(number);
		}
		else switch (type) {
		case PropertyType::Bool:
			if (!value.IsBool()) return false;
			out.BoolValue = value.AsBoolOr(false); break;
		case PropertyType::Int64: case PropertyType::Enum: case PropertyType::FlagEnum:
			if (!Decimal(value, out.IntValue)) return false;
			break;
		case PropertyType::UInt64:
			if (!Decimal(value, out.UIntValue)) return false;
			break;
		case PropertyType::Float: case PropertyType::Double: {
			const double max = type == PropertyType::Float ? std::numeric_limits<float>::max() : std::numeric_limits<double>::max();
			if (!Number(value, -max, max, false, out.FloatValue)) return false;
			if (type == PropertyType::Float) out.FloatValue = static_cast<float>(out.FloatValue);
			break;
		}
		case PropertyType::String:
			if (!value.IsString() || value.AsStringOr().size() > 65536) return false;
			out.StringValue = value.AsStringOr(); break;
		default: {
			const auto* id = value.FindMember("id");
			const auto* kind = value.FindMember("kind");
			if (!value.IsObject() || !id || !kind || !kind->IsString() || !Decimal(*id, out.UIntValue)) return false;
			const std::string kindName = kind->AsStringOr();
			if (type == PropertyType::EntityRef && kindName == "prefab") out.StringValue = "prefab";
			else if (kindName != ToString(type)) return false;
			if (type == PropertyType::ComponentRef || type == PropertyType::TextureRef) {
				const auto* text = value.FindMember(type == PropertyType::ComponentRef ? "component" : "slice");
				if (!text || !text->IsString() || text->AsStringOr().size() > 4096) return false;
				out.StringValue = text->AsStringOr();
			}
			break;
		}
		}
		error.clear();
		return true;
	}

	bool IsSupported(const PropertyDescriptor& field) {
		const auto& meta = field.Metadata;
		if (field.Type == PropertyType::StringList) return true;
		if (field.Type == PropertyType::NestedList || field.Type == PropertyType::Dictionary)
			return ScriptCollectionValue::IsScalar(meta.ListItemType);
		if (field.Type != PropertyType::List) return IsSupported(field.Type);
		if (meta.ListItemFields.empty()) return IsSupported(meta.ListItemType);
		return std::all_of(meta.ListItemFields.begin(), meta.ListItemFields.end(), [](const auto& item) {
			return !item.Name.empty() && IsSupported(item.Type);
		});
	}

	bool Encode(const PropertyDescriptor& field, const PropertyValue& value, Json::Value& out, std::string& error) {
		if (field.Type != value.Type) { error = "invalid_type"; return false; }
		if (IsSupported(field.Type)) return Encode(value, out, error);
		if (!IsSupported(field)) { error = "unsupported_field_type"; return false; }
		const auto& meta = field.Metadata;
		const auto& schema = meta.ListItemFields;
		out = Json::Value::MakeArray();
		if (field.Type == PropertyType::StringList) {
			for (const auto& item : value.StringListValue) out.Append(item);
		} else if (field.Type == PropertyType::List) {
			for (const auto& item : value.ListValue) {
				Json::Value row;
				if (schema.empty()) {
					if (item.Type != meta.ListItemType) { error = "invalid_type"; return false; }
					if (!Encode(item, row, error)) return false;
				} else {
					if (item.ListValue.size() != schema.size()) { error = "invalid_row"; return false; }
					row = Json::Value::MakeObject();
					for (size_t i = 0; i < schema.size(); ++i) {
						Json::Value part;
						if (item.ListValue[i].Type != schema[i].Type) { error = "invalid_type"; return false; }
						if (!Encode(item.ListValue[i], part, error)) return false;
						row.AddMember(schema[i].Name, std::move(part));
					}
				}
				out.Append(std::move(row));
			}
		} else {
			Json::Value root;
			if (!ScriptCollectionValue::Decode(field.Type, value.StringValue, meta.ListItemType, root, error)) {
				error = "invalid_collection";
				return false;
			}
			const auto& items = *root.FindMember("items");
			if (items.IsNull()) { out = Json::Value(); error.clear(); return true; }
			for (const auto& item : items.GetArray()) {
				if (item.IsNull()) { out.Append(Json::Value()); continue; }
				auto row = Json::Value::MakeArray();
				for (const auto& part : item.GetArray()) {
					if (part.IsNull() || (field.Type == PropertyType::Dictionary && row.GetArray().empty())) row.Append(part);
					else {
						Json::Value encoded;
						if (!Encode(PropertyValue::FromString(meta.ListItemType, part.AsStringOr()), encoded, error)) return false;
						row.Append(std::move(encoded));
					}
				}
				out.Append(std::move(row));
			}
		}
		error.clear();
		return true;
	}

	bool Decode(const PropertyDescriptor& field, const Json::Value& value, PropertyValue& out, std::string& error) {
		if (IsSupported(field.Type)) return Decode(field.Type, value, out, error);
		if (!IsSupported(field)) { error = "unsupported_field_type"; return false; }
		const auto& meta = field.Metadata;
		const auto& schema = meta.ListItemFields;
		const bool structured = field.Type == PropertyType::NestedList || field.Type == PropertyType::Dictionary;
		auto invalid = [&]() { error = "invalid_collection"; return false; };
		if (!value.IsArray() && !(structured && value.IsNull())) return invalid();
		PropertyValue decoded;
		decoded.Type = field.Type;
		auto items = value.IsNull() ? Json::Value() : Json::Value::MakeArray();
		if (value.IsArray()) for (const auto& item : value.GetArray()) {
			if (field.Type == PropertyType::StringList) {
				if (!item.IsString() || item.AsStringOr().size() > 65536) return invalid();
				decoded.StringListValue.push_back(item.AsStringOr());
			} else if (field.Type == PropertyType::List) {
				auto& row = decoded.ListValue.emplace_back();
				if (schema.empty()) {
					if (!Decode(meta.ListItemType, item, row, error)) return false;
				} else {
					if (!item.IsObject() || item.GetMembers().size() != schema.size()) return invalid();
					row.Type = PropertyType::List;
					for (const auto& column : schema) {
						const auto* part = item.FindMember(column.Name);
						if (!part) return invalid();
						if (!Decode(column.Type, *part, row.ListValue.emplace_back(), error)) return false;
					}
				}
			} else {
				if (item.IsNull() && field.Type == PropertyType::NestedList) { items.Append(Json::Value()); continue; }
				if (!item.IsArray()) return invalid();
				auto row = Json::Value::MakeArray();
				for (const auto& part : item.GetArray()) {
					if (field.Type == PropertyType::Dictionary && row.GetArray().empty()) {
						if (!part.IsString()) return invalid();
						row.Append(part);
					} else if (part.IsNull() && meta.ListItemType == PropertyType::String) row.Append(Json::Value());
					else {
						PropertyValue scalar;
						if (!Decode(meta.ListItemType, part, scalar, error)) return false;
						row.Append(scalar.ToString());
					}
				}
				items.Append(std::move(row));
			}
		}
		if (structured) {
			auto root = Json::Value::MakeObject();
			root.AddMember("version", 1);
			root.AddMember("kind", std::string(ToString(field.Type)));
			root.AddMember("leaf", std::string(ToString(meta.ListItemType)));
			if (field.Type == PropertyType::Dictionary) root.AddMember("comparer", "ordinal");
			root.AddMember("items", std::move(items));
			// Validate before canonical sorting, which requires well-formed key/value pairs.
			decoded.StringValue = Json::Stringify(root);
			if (!ScriptCollectionValue::Decode(field.Type, decoded.StringValue, meta.ListItemType, root, error)) return invalid();
			decoded.StringValue = ScriptCollectionValue::Encode(std::move(root));
		}
		out = std::move(decoded);
		error.clear();
		return true;
	}
}
