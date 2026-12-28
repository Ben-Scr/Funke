#include <doctest/doctest.h>

#include "Serialization/Json.hpp"
#include "Utils/CharConv.hpp"

#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <string>
#include <vector>

// Include Windows after Json to exercise the GetObject macro collision seen by consumers.
#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

// These inline JSON consumers must also compile with the Windows macros active.
#include "Assets/AssetRegistry.hpp"
#include "Project/EngineSdk.hpp"

using namespace Funke;

TEST_CASE("Json::Value object members remain accessible after Windows headers") {
	Json::Value object = Json::Value::MakeObject();
	object.AddMember("name", Json::Value("before"));
	auto& members = object.GetMembers();
	REQUIRE(members.size() == 1);
	members.front().second = Json::Value("after");
	const Json::Value& readOnly = object;
	REQUIRE(readOnly.GetMembers().size() == 1);
	CHECK(readOnly.GetMembers().front().first == "name");
	CHECK(readOnly.GetMembers().front().second.AsStringOr() == "after");
	CHECK(object.FindMember("name")->AsStringOr() == "after");
}

TEST_CASE("Json::Value object member reads preserve non-object values") {
	Json::Value number(42);
	CHECK(number.GetMembers().empty());
	const Json::Value& readOnly = number;
	CHECK(readOnly.GetMembers().empty());
	CHECK(number.IsNumber());
	CHECK(number.AsIntOr(0) == 42);
}

// Scalar constructors set the right Type and the Is* predicates agree with it.
TEST_CASE("Json::Value scalar constructors report the matching type") {
	Json::Value nullValue;
	CHECK(nullValue.IsNull());
	CHECK(nullValue.GetType() == Json::Value::Type::Null);

	Json::Value explicitNull(nullptr);
	CHECK(explicitNull.IsNull());

	Json::Value boolValue(true);
	CHECK(boolValue.IsBool());
	CHECK_FALSE(boolValue.IsNumber());
	CHECK(boolValue.AsBoolOr(false) == true);

	Json::Value intValue(42);
	CHECK(intValue.IsNumber());
	CHECK(intValue.AsIntOr(0) == 42);

	Json::Value doubleValue(3.5);
	CHECK(doubleValue.IsNumber());
	CHECK(doubleValue.AsDoubleOr(0.0) == doctest::Approx(3.5));

	Json::Value stringValue(std::string("hello"));
	CHECK(stringValue.IsString());
	CHECK(stringValue.AsStringOr() == "hello");

	Json::Value cstrValue("world");
	CHECK(cstrValue.IsString());
	CHECK(cstrValue.AsStringOr("fallback") == "world");
}

// MakeObject/MakeArray produce the container kinds, and the As*Or accessors
// fall back when the stored type doesn't match the requested scalar.
TEST_CASE("Json::Value containers and typed accessors fall back on type mismatch") {
	Json::Value obj = Json::Value::MakeObject();
	CHECK(obj.IsObject());
	CHECK_FALSE(obj.IsArray());

	Json::Value arr = Json::Value::MakeArray();
	CHECK(arr.IsArray());
	CHECK_FALSE(arr.IsObject());

	// A string isn't a number/bool, so the typed accessors return the fallback.
	Json::Value text("not a number");
	CHECK(text.AsIntOr(7) == 7);
	CHECK(text.AsDoubleOr(1.25) == doctest::Approx(1.25));
	CHECK(text.AsBoolOr(true) == true);
	CHECK(text.AsUInt64Or(99ull) == 99ull);

	// A number isn't a string -> string fallback is returned verbatim.
	Json::Value number(5);
	CHECK(number.AsStringOr("missing") == "missing");
}

// UInt64/Int64 constructors preserve exact integers beyond double's 2^53 range.
TEST_CASE("Json::Value preserves wide integer values exactly") {
	const uint64_t big = 0xFFFFFFFFFFFFFFFFull; // would lose precision as double
	Json::Value u(big);
	CHECK(u.IsNumber());
	CHECK(u.GetNumberKind() == Json::Value::NumberKind::UInt64);
	CHECK(u.AsUInt64Or(0) == big);

	const int64_t signedBig = -9000000000000000000ll;
	Json::Value i(signedBig);
	CHECK(i.IsNumber());
	CHECK(i.GetNumberKind() == Json::Value::NumberKind::Int64);
	CHECK(i.AsInt64Or(0) == signedBig);
}

// AddMember inserts a keyed value; FindMember returns a pointer to it, or null
// for a key that is absent.
TEST_CASE("Json::Value AddMember and FindMember round-trip keyed members") {
	Json::Value obj = Json::Value::MakeObject();
	obj.AddMember("name", Json::Value("Funke"));
	obj.AddMember("count", Json::Value(3));

	const Json::Value* name = obj.FindMember("name");
	REQUIRE(name != nullptr);
	CHECK(name->IsString());
	CHECK(name->AsStringOr() == "Funke");

	const Json::Value* count = obj.FindMember("count");
	REQUIRE(count != nullptr);
	CHECK(count->AsIntOr(0) == 3);

	CHECK(obj.FindMember("missing") == nullptr);

	// AddMember returns a reference to the inserted value.
	Json::Value& added = obj.AddMember("flag", Json::Value(true));
	CHECK(added.AsBoolOr(false) == true);
}

// Append grows the array and the elements keep their values and order.
TEST_CASE("Json::Value Append builds an ordered array") {
	Json::Value arr = Json::Value::MakeArray();
	arr.Append(Json::Value(1));
	arr.Append(Json::Value("two"));
	arr.Append(Json::Value(true));

	REQUIRE(arr.IsArray());
	const Json::Value::Array& elems = arr.GetArray();
	REQUIRE(elems.size() == 3);
	CHECK(elems[0].AsIntOr(0) == 1);
	CHECK(elems[1].AsStringOr() == "two");
	CHECK(elems[2].AsBoolOr(false) == true);
}

// Parse -> Stringify -> Parse must preserve a nested document covering every
// scalar kind plus objects and arrays.
TEST_CASE("Json round-trip preserves nested objects, arrays, and scalars") {
	const std::string source =
		R"({"name":"index","count":7,"ratio":2.5,"enabled":true,"empty":null,)"
		R"("tags":["a","b","c"],"nested":{"x":1,"y":2}})";

	std::string firstError;
	Json::Value first = Json::Parse(source, &firstError);
	REQUIRE(first.IsObject());

	const std::string serialized = Json::Stringify(first);

	std::string secondError;
	Json::Value second = Json::Parse(serialized, &secondError);
	REQUIRE(second.IsObject());

	CHECK(second.FindMember("name")->AsStringOr() == "index");
	CHECK(second.FindMember("count")->AsIntOr(0) == 7);
	CHECK(second.FindMember("ratio")->AsDoubleOr(0.0) == doctest::Approx(2.5));
	CHECK(second.FindMember("enabled")->AsBoolOr(false) == true);

	const Json::Value* empty = second.FindMember("empty");
	REQUIRE(empty != nullptr);
	CHECK(empty->IsNull());

	const Json::Value* tags = second.FindMember("tags");
	REQUIRE(tags != nullptr);
	REQUIRE(tags->IsArray());
	REQUIRE(tags->GetArray().size() == 3);
	CHECK(tags->GetArray()[0].AsStringOr() == "a");
	CHECK(tags->GetArray()[2].AsStringOr() == "c");

	const Json::Value* nested = second.FindMember("nested");
	REQUIRE(nested != nullptr);
	REQUIRE(nested->IsObject());
	CHECK(nested->FindMember("x")->AsIntOr(0) == 1);
	CHECK(nested->FindMember("y")->AsIntOr(0) == 2);
}

// A string with quote, backslash, and newline must survive Stringify -> Parse
// (these characters require JSON escaping).
TEST_CASE("Json round-trip preserves strings needing escaping") {
	const std::string tricky = "quote:\" backslash:\\ newline:\n end";

	Json::Value obj = Json::Value::MakeObject();
	obj.AddMember("text", Json::Value(tricky));

	const std::string serialized = Json::Stringify(obj);
	// The serialized form must escape, not embed, the raw control character.
	CHECK(serialized.find('\n') == std::string::npos);

	Json::Value parsed = Json::Parse(serialized);
	REQUIRE(parsed.IsObject());
	const Json::Value* text = parsed.FindMember("text");
	REQUIRE(text != nullptr);
	CHECK(text->AsStringOr() == tricky);

	// EscapeString emits an escaped backslash sequence for a backslash input.
	const std::string escaped = Json::EscapeString("a\\b");
	CHECK(escaped.find("\\\\") != std::string::npos);
}

// Malformed input must yield a value that is not an object, matching the guard
// in EditorPreferences ( if (!root.IsObject()) ... bail ).
TEST_CASE("Json::Parse on malformed input returns a non-object value") {
	std::string error;
	Json::Value bad = Json::Parse("{ this is not valid json", &error);
	CHECK_FALSE(bad.IsObject());

	Json::Value empty = Json::Parse("", nullptr);
	CHECK_FALSE(empty.IsObject());

	Json::Value garbage = Json::Parse("@@@", nullptr);
	CHECK_FALSE(garbage.IsObject());

	// TryParse signals failure via its bool return on the same malformed text.
	Json::Value out;
	CHECK_FALSE(Json::TryParse("{ broken", out));

	// A well-formed scalar parses successfully but still isn't an object.
	Json::Value scalar;
	CHECK(Json::TryParse("123", scalar));
	CHECK(scalar.IsNumber());
	CHECK_FALSE(scalar.IsObject());
}

TEST_CASE("Json parser preserves last duplicate member value without retaining duplicates") {
	Json::Value parsed;
	std::string error;
	REQUIRE(Json::TryParse(R"({"mode":"first","mode":"last","enabled":true})", parsed, &error));
	REQUIRE(parsed.IsObject());
	CHECK(parsed.GetMembers().size() == 2);

	const Json::Value* mode = parsed.FindMember("mode");
	REQUIRE(mode != nullptr);
	CHECK(mode->AsStringOr() == "last");
	CHECK(parsed.FindMember("enabled")->AsBoolOr(false));
}

TEST_CASE("Json parser accepts a large object with unique members") {
	constexpr std::size_t memberCount = 4096;
	std::string source = "{";
	for (std::size_t i = 0; i < memberCount; ++i) {
		if (i != 0) source.push_back(',');
		source += "\"key" + std::to_string(i) + "\":" + std::to_string(i);
	}
	source.push_back('}');

	Json::Value parsed;
	std::string error;
	REQUIRE(Json::TryParse(source, parsed, &error));
	REQUIRE(parsed.IsObject());
	CHECK(parsed.GetMembers().size() == memberCount);
	CHECK(parsed.FindMember("key0")->AsUInt64Or(memberCount) == 0);
	CHECK(parsed.FindMember("key4095")->AsUInt64Or(0) == memberCount - 1);
}

TEST_CASE("Large JSON objects compare by key, including nested values and mixed numeric kinds") {
	auto left = Json::Value::MakeObject();
	auto right = Json::Value::MakeObject();
	for (int i = 0; i < 128; ++i) {
		left.AddMemberUnchecked("item" + std::to_string(i), Json::Value(i));
		right.AddMemberUnchecked("item" + std::to_string(127 - i), Json::Value(double(127 - i)));
	}
	left.AddMember("meta", Json::Parse(R"({"label":"test","sizes":[1,2,3]})"));
	right.AddMember("meta", Json::Parse(R"({"sizes":[1,2,3],"label":"test"})"));
	CHECK(left == right);
	right.AddMember("meta", Json::Parse(R"({"label":"test","sizes":[1,2,4]})"));
	CHECK_FALSE(left == right);
	right = left;
	right.GetMembers().back().first = "other";
	CHECK_FALSE(left == right);
}

TEST_CASE("Json parser rejects objects beyond the member budget") {
	constexpr std::size_t memberCount = 64u * 1024u + 1u;
	std::string source = "{";
	for (std::size_t i = 0; i < memberCount; ++i) {
		if (i != 0) source.push_back(',');
		source += "\"key" + std::to_string(i) + "\":null";
	}
	source.push_back('}');

	Json::Value parsed;
	std::string error;
	CHECK_FALSE(Json::TryParse(source, parsed, &error));
	CHECK(error.find("maximum member count") != std::string::npos);
}

// funke schema learns the keys a component reader accepts from these calls.
TEST_CASE("Json key lookup recorder sees lookups and enumerations only while installed") {
	struct Recorder final : Json::KeyLookupRecorder {
		std::vector<std::string> Keys;
		int Enumerations = 0;
		void Looked(const Json::Value&, std::string_view key) override { Keys.emplace_back(key); }
		void Enumerated(const Json::Value&) override { ++Enumerations; }
	} recorder;

	Json::Value object = Json::Value::MakeObject();
	object.AddMember("posX", 1.0);
	const Json::Value& constObject = object;

	CHECK(constObject.FindMember("posX"));
	CHECK(recorder.Keys.empty());

	Json::SetKeyLookupRecorder(&recorder);
	CHECK(constObject.FindMember("posX"));
	CHECK_FALSE(object.FindMember("posY"));
	CHECK(constObject.GetObject().size() == 1);
	Json::Value number(3);
	CHECK_FALSE(number.FindMember("ignored"));
	Json::SetKeyLookupRecorder(nullptr);

	CHECK(recorder.Keys == std::vector<std::string>{ "posX", "posY" });
	CHECK(recorder.Enumerations == 1);
	CHECK(constObject.FindMember("posX"));
	CHECK(recorder.Keys.size() == 2);
}

TEST_CASE("Fast number parsing gives the same bits as std::from_chars") {
	const auto check = [](const std::string& text) {
		INFO(text);
		const char* first = text.data();
		const char* last = first + text.size();
#if FUNKE_CHARCONV_STREAM_FLOAT
		// This standard library has no usable std::from_chars for floats (macOS below 26), so plain numbers are
		// compared with strtod, which rounds correctly too. The tests run in the "C" locale.
		if (text.empty() || text.front() == ' ' || text.front() == '+') return;
		const auto compare = [&]<typename T, typename Bits>(T exact, const char* end, Bits) {
			if (end != last || !std::isnormal(exact)) return;
			T fast = -7;
			const auto parsed = Funke::CharConv::ParseFloat(first, last, fast);
			CHECK(parsed.ec == std::errc{});
			CHECK(parsed.ptr == last);
			CHECK(std::bit_cast<Bits>(fast) == std::bit_cast<Bits>(exact));
		};
		char* end = nullptr;
		const float exactFloat = std::strtof(first, &end);
		compare(exactFloat, end, uint32_t{});
		const double exactDouble = std::strtod(first, &end);
		compare(exactDouble, end, uint64_t{});
#else
		float fast = -7.0f, exact = -7.0f;
		const auto a = Funke::CharConv::ParseFloat(first, last, fast);
		const auto b = std::from_chars(first, last, exact);
		CHECK(a.ec == b.ec);
		CHECK(a.ptr == b.ptr);
		if (b.ec == std::errc{} && exact == exact) CHECK(std::bit_cast<uint32_t>(fast) == std::bit_cast<uint32_t>(exact));
		double fastDouble = -7.0, exactDouble = -7.0;
		const auto c = Funke::CharConv::ParseFloat(first, last, fastDouble);
		const auto d = std::from_chars(first, last, exactDouble);
		CHECK(c.ec == d.ec);
		CHECK(c.ptr == d.ptr);
		if (d.ec == std::errc{} && exactDouble == exactDouble) CHECK(std::bit_cast<uint64_t>(fastDouble) == std::bit_cast<uint64_t>(exactDouble));
#endif
	};
	for (const char* text : { "0", "-0", "0.0", "-0.0", "1", "-1", ".5", "-.5", "5.", ".", "-", "", "+1", " 1", "abc", "1abc", "1.5.5", "1e", "1e+", "1e-",
		"1e5", "1E5", "1e+5", "1e-5", "1.5e22", "1e23", "1e-22", "1e-23", "3.4028235e38", "3.4028236e38", "1e39", "1e-45", "1e-46", "1.17549435e-38",
		"9007199254740992", "9007199254740993", "18446744073709551615", "99999999999999999999", "0.1", "0.2", "0.30000000000000004", "123456789.123456789",
		"16777217", "16777219", "33554435", "1.00000005960464477539", "1.00000017881393432617", "0.000000000000000000000001", "inf", "nan", "-inf",
		"1e00005", "1e-00005", "1e99999", "1e-99999", "0e99999", "1/2", "7 8" }) check(text);
	// What exporters write: fixed and shortest decimals of all sizes.
	std::mt19937_64 random(20261222);
	for (int i = 0; i < 40000; ++i) {
		const double value = (static_cast<double>(random() % 2000001) - 1000000.0) / static_cast<double>(1 + random() % 100000);
		char text[64];
		std::snprintf(text, sizeof text, (i & 1) ? "%.*f" : "%.*g", static_cast<int>(random() % 12), value);
		check(text);
		const auto bits = std::bit_cast<float>(static_cast<uint32_t>(random()));
		if (!std::isfinite(bits)) continue;
		const auto end = std::to_chars(text, text + sizeof text, bits).ptr;
		check(std::string(text, end));
	}
}

TEST_CASE("Json numeric fallbacks reject non-finite doubles before integer conversion") {
	for (double n : { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
		-std::numeric_limits<double>::infinity() }) {
		const Json::Value value(n);
		CHECK(value.AsIntOr(77) == 77);
		CHECK(value.AsInt64Or(78) == 78);
		CHECK(value.AsUInt64Or(79) == 79);
	}
	CHECK(Json::Value(42.75).AsIntOr(0) == 42);
	CHECK(Json::Value(double(INT32_MAX)).AsIntOr(0) == INT32_MAX);
	CHECK(Json::Value(double(INT64_MIN)).AsInt64Or(0) == INT64_MIN);
	CHECK(Json::Value(0.0).AsUInt64Or(1) == 0);
}
