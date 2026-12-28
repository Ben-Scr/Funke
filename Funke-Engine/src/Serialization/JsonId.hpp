#pragma once

#include "Serialization/Json.hpp"
#include <charconv>
#include <cmath>
#include <optional>

namespace Funke::Json {
	inline std::optional<uint64_t> ParseDecimalId(std::string_view text) {
		if (text.empty()) return std::nullopt;
		uint64_t id;
		const auto end = text.data() + text.size();
		const auto result = std::from_chars(text.data(), end, id);
		if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
		return id;
	}

	inline std::optional<uint64_t> ReadId(const Value& value) {
		if (value.IsString()) return ParseDecimalId(value.AsStringOr());
		if (!value.IsNumber()) return std::nullopt;
		if (value.GetNumberKind() == Value::NumberKind::Int64 && value.AsInt64Or(-1) < 0)
			return std::nullopt;
		if (value.GetNumberKind() == Value::NumberKind::Double) {
			// A rounded floating-point ID can refer to a different asset.
			const double n = value.AsDoubleOr(-1);
			if (!(n >= 0 && n < 9007199254740992.0) || std::floor(n) != n) return std::nullopt;
		}
		return value.AsUInt64Or(0);
	}

	inline const Value* AssetIdentity(const Value& meta) {
		if (const auto* id = meta.FindMember("AssetGUID")) return id;
		return meta.FindMember("uuid");
	}
}
