#pragma once
#include "Serialization/Json.hpp"

namespace Funke::Json {
	// Validate the full input but retain only the requested top-level object member.
	// Discarded objects skip duplicate-key diagnostics. The retained member uses last-wins parsing.
	bool TryParseObjectMember(std::string_view text, std::string_view member, Value& out, std::string* error);
}
