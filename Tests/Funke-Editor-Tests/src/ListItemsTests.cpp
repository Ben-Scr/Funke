#include "EditorTestsPch.hpp"
#include "Inspector/ColorClipboard.hpp"
#include "Inspector/ListItems.hpp"

#include <doctest/doctest.h>

using namespace Funke;

namespace {
	PropertyValue Texts(std::initializer_list<const char*> items) {
		PropertyValue list;
		list.Type = PropertyType::StringList;
		for (const char* item : items) list.StringListValue.emplace_back(item);
		return list;
	}
}

TEST_CASE("ListItems moves an entry to the place it is dropped on") {
	auto list = Texts({ "a", "b", "c", "d" });
	CHECK(ListItems::Move(list, 0, 2));
	CHECK(list.StringListValue == std::vector<std::string>{ "b", "c", "a", "d" });
	CHECK(ListItems::Move(list, 3, 0));
	CHECK(list.StringListValue == std::vector<std::string>{ "d", "b", "c", "a" });
	CHECK_FALSE(ListItems::Move(list, 1, 1));
	CHECK_FALSE(ListItems::Move(list, 1, 4));
}

TEST_CASE("ListItems duplicates and removes entries") {
	auto list = Texts({ "a", "b", "c" });
	CHECK(ListItems::Duplicate(list, 1));
	CHECK(list.StringListValue == std::vector<std::string>{ "a", "b", "b", "c" });
	CHECK(ListItems::Remove(list, { 0, 2, 9 }));
	CHECK(list.StringListValue == std::vector<std::string>{ "b", "c" });
	CHECK_FALSE(ListItems::Remove(list, { 5 }));
}

TEST_CASE("ListItems edits members of object entries, including ones an older save lacks") {
	PropertyDescriptor d;
	d.Name = "Waves";
	d.Type = PropertyType::List;
	PropertyMetadata::ListItemField count, name;
	count.Name = "Count";
	count.Type = PropertyType::Int32;
	name.Name = "Name";
	name.Type = PropertyType::String;
	d.Metadata.ListItemFields = { count, name };

	PropertyValue list;
	list.Type = PropertyType::List;
	ListItems::Add(list, d.Metadata);
	REQUIRE(ListItems::Count(list) == 1);
	list.ListValue[0].ListValue.pop_back();
	CHECK(ListItems::Get(list, d.Metadata, 0, 1).Type == PropertyType::String);

	PropertyValue text;
	text.Type = PropertyType::String;
	text.StringValue = "boss";
	CHECK(ListItems::Put(list, d.Metadata, 0, 1, text));
	CHECK(ListItems::Get(list, d.Metadata, 0, 1).StringValue == "boss");
	CHECK_FALSE(ListItems::Put(list, d.Metadata, 1, 1, text));

	const auto row = ListItems::Describe(d, 0, 0);
	CHECK(row.Name == "Waves[0].Count");
	CHECK(row.Type == PropertyType::Int32);
}

TEST_CASE("ListItems signatures keep entries of different types apart") {
	PropertyDescriptor a, b;
	a.Type = b.Type = PropertyType::List;
	a.Metadata.ListItemType = b.Metadata.ListItemType = PropertyType::ComponentRef;
	a.Metadata.ComponentTypeName = "Sprite Renderer";
	b.Metadata.ComponentTypeName = "Rigidbody 2D";
	CHECK(ListItems::Signature(a) != ListItems::Signature(b));
	b.Metadata.ComponentTypeName = a.Metadata.ComponentTypeName;
	CHECK(ListItems::Signature(a) == ListItems::Signature(b));
}

TEST_CASE("ColorClipboard keeps HDR colors and reads hex") {
	const std::array<float, 4> hdr{ 4.25f, .1f, 0.f, .5f };
	const auto back = ColorClipboard::Parse(ColorClipboard::Format(hdr).c_str());
	REQUIRE(back);
	CHECK(*back == hdr);
	const auto hex = ColorClipboard::Parse(" #ff000080 ");
	REQUIRE(hex);
	CHECK((*hex)[0] == 1.f);
	CHECK((*hex)[3] == doctest::Approx(128 / 255.f));
	CHECK_FALSE(ColorClipboard::Parse("hello"));
	CHECK_FALSE(ColorClipboard::Parse(nullptr));
}
