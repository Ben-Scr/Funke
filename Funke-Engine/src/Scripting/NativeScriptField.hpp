#pragma once

#include "Inspector/PropertyRegistration.hpp"
#include "Scripting/NativeScriptRegistry.hpp"
#include "Scene/ComponentRef.hpp"
#include "Utils/CharConv.hpp"

#include "Inspector/ScriptCollectionValue.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <deque>
#include <map>
#include <unordered_map>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Funke {

	class NativeScript;

	inline constexpr uint32_t k_NativeScriptAbiVersion = 11;

	// Strings and callbacks remain owned by the script DLL. Get copies into a caller-owned buffer.
	struct NativeItemField {
		const char* Name;
		PropertyType Type;
	};

	struct NativeScriptField {
		const char* Name = nullptr;
		const char* DisplayName = nullptr;
		const char* Tooltip = nullptr;
		PropertyType Type = PropertyType::None;
		PropertyType ItemType = PropertyType::None;
		const NativeItemField* (*GetItemFields)(uint32_t*) noexcept = nullptr;
		const char* ComponentType = nullptr;
		const char* (*GetComponentType)() = nullptr;
		const char* Header = nullptr;
		const char* EnabledIfField = nullptr;
		const char* EnabledIfValue = nullptr;
		float Space = 0;
		int HeaderSize = 0;
		bool ReadOnly = false;
		bool HasClamp = false;
		double ClampMin = 0.0;
		double ClampMax = 0.0;
		uint32_t (*Get)(const NativeScript*, char*, uint32_t) noexcept = nullptr;
		bool (*Set)(NativeScript*, const char*, uint32_t) noexcept = nullptr;
		const char* (*GetEnumOption)(uint32_t, int64_t*) noexcept = nullptr;

		constexpr NativeScriptField WithHeader(const char* label, int size = 0) const {
			auto result = *this;
			result.Header = label;
			result.HeaderSize = size;
			return result;
		}
		constexpr NativeScriptField WithSpace(float height = 8) const {
			auto result = *this;
			result.Space = height;
			return result;
		}
		constexpr NativeScriptField EnabledIf(const char* field, const char* value = "true") const {
			auto result = *this;
			result.EnabledIfField = field;
			result.EnabledIfValue = value;
			return result;
		}
		constexpr NativeScriptField WithTooltip(const char* text) const {
			auto result = *this;
			result.Tooltip = text;
			return result;
		}
		constexpr NativeScriptField WithClamp(double min, double max) const {
			auto result = *this;
			result.HasClamp = true;
			result.ClampMin = min;
			result.ClampMax = max;
			return result;
		}
		constexpr NativeScriptField AsReadOnly() const {
			auto result = *this;
			result.ReadOnly = true;
			return result;
		}
	};

	namespace NativeFields {
		namespace detail {
			template<typename T> struct MemberTraits;
			template<typename TClass, typename TValue>
			struct MemberTraits<TValue TClass::*> {
				using Class = TClass;
				using Value = TValue;
			};

			template<typename T>
			bool ParseNumber(std::string_view text, T& value) {
				if (text.empty()) return false;
				const char* begin = text.data();
				const char* end = begin + text.size();
				std::from_chars_result result;
				if constexpr (std::is_floating_point_v<T>) {
					result = CharConv::ParseFloat(begin, end, value);
					if (!std::isfinite(value)) return false;
				} else {
					result = std::from_chars(begin, end, value);
				}
				return result.ec == std::errc{} && result.ptr == end;
			}

			template<typename T>
			bool Parse(std::string_view text, T& value) {
				if constexpr (std::is_same_v<T, std::vector<std::string>>) {
					value = PropertyValue::FromString(PropertyType::StringList, std::string(text)).StringListValue;
					return true;
				} else if constexpr (std::is_same_v<T, std::string>) {
					value.assign(text);
					return true;
				} else if constexpr (std::is_same_v<T, bool>) {
					if (text == "true" || text == "True" || text == "1") { value = true; return true; }
					if (text == "false" || text == "False" || text == "0") { value = false; return true; }
					return false;
				} else if constexpr (std::is_enum_v<T>) {
					std::underlying_type_t<T> parsed{};
					if (!ParseNumber(text, parsed)) return false;
					value = static_cast<T>(parsed);
					return true;
				} else if constexpr (std::is_arithmetic_v<T>) {
					return ParseNumber(text, value);
				} else {
					constexpr auto type = Properties::detail::DeducePropertyType<T>();
					constexpr bool integer = type == PropertyType::IntVec2 || type == PropertyType::IntVec3 || type == PropertyType::IntVec4;
					constexpr uint32_t count = type == PropertyType::Vec2 || type == PropertyType::IntVec2 ? 2
						: type == PropertyType::Vec3 || type == PropertyType::IntVec3 ? 3 : 4;
					PropertyValue parsed;
					parsed.Type = type;
					for (uint32_t i = 0; i < count; ++i) {
						const size_t comma = text.find(',');
						if ((i + 1 < count) != (comma != std::string_view::npos)) return false;
						const auto part = text.substr(0, comma);
						if constexpr (integer) {
							if (!ParseNumber(part, parsed.IntVec[i])) return false;
						} else {
							if (!ParseNumber(part, parsed.FloatVec[i])) return false;
						}
						if (comma != std::string_view::npos) text.remove_prefix(comma + 1);
					}
					Properties::detail::Unbox(parsed, value);
					return true;
				}
			}
		}

		namespace detail {
			// A candidate may be a method, a type, a private field, a static or simply absent.
			template<class Object, bool Columns = false, class Visitor>
			void VisitMembers(Visitor&& visit) {
#if defined(FUNKE_NATIVE_AUTO_FIELDS) && FUNKE_NATIVE_AUTO_FIELDS
#define FNK_VISIT_NATIVE_MEMBER(Name) \
	if constexpr (requires { &Object::Name; }) { \
		if constexpr (std::is_member_object_pointer_v<decltype(&Object::Name)>) \
			visit.template operator()<&Object::Name>(#Name); \
	}
				if constexpr (Columns) {
#include <FunkeNativeColumns.inl>
				} else {
#include <FunkeNativeMembers.inl>
				}
#undef FNK_VISIT_NATIVE_MEMBER
#endif
			}

			template<class T> struct Vector { using Item = void; };
			FUNKE_API std::string ComponentName(const std::type_info& type);
			FUNKE_API std::string EntityId(const Entity& entity);
			FUNKE_API bool ResolveEntity(const NativeScript& script, std::string_view text, Entity& result);

			template<class T> struct Target { using Type = void; };
			template<class T> struct Target<ComponentRef<T>> { using Type = std::remove_const_t<T>; };

			template<class T>
			const char* TargetName() {
				using Component = typename Target<T>::Type;
				static const std::string name = []() -> std::string {
					if constexpr (std::is_base_of_v<NativeScript, Component>) {
						const char* registered = NativeScriptRegistry::NameOfType(typeid(Component));
						return registered ? "cpp:" + std::string(registered) : std::string();
					} else return ComponentName(typeid(Component));
				}();
				return name.c_str();
			}

			template<class T> struct Vector<std::vector<T>> { using Item = T; };
			template<class T> struct Dictionary { using Item = void; };
			template<class T> struct Dictionary<std::map<std::string, T>> { using Item = T; };
			template<class T> struct Dictionary<std::unordered_map<std::string, T>> { using Item = T; };

			template<class T> using Element = typename Vector<T>::Item;
			template<class T> using Mapped = typename Dictionary<T>::Item;
			template<class T> using Leaf = std::conditional_t<!std::is_void_v<Mapped<T>>, Mapped<T>,
				std::conditional_t<!std::is_void_v<Element<Element<T>>>, Element<Element<T>>, Element<T>>>;

			template<class T>
			constexpr PropertyType FieldType() {
				if constexpr (std::is_same_v<T, Entity>) return PropertyType::EntityRef;
				else if constexpr (!std::is_void_v<typename Target<T>::Type>) return PropertyType::ComponentRef;
				else if constexpr (std::is_same_v<T, std::vector<std::string>>) return PropertyType::StringList;
				else if constexpr (!std::is_void_v<Mapped<T>>) {
					return !std::is_arithmetic_v<Mapped<T>> && !std::is_enum_v<Mapped<T>> && !std::is_same_v<Mapped<T>, std::string> ? PropertyType::None : PropertyType::Dictionary;
				} else if constexpr (!std::is_void_v<Element<Element<T>>>) {
					return !std::is_arithmetic_v<Leaf<T>> && !std::is_enum_v<Leaf<T>> && !std::is_same_v<Leaf<T>, std::string> ? PropertyType::None : PropertyType::NestedList;
				} else if constexpr (!std::is_void_v<Element<T>>) {
					if constexpr (Properties::detail::DeducePropertyType<Element<T>>() != PropertyType::None) return PropertyType::List;
					else if constexpr (std::is_aggregate_v<Element<T>> && std::is_class_v<Element<T>> && std::is_default_constructible_v<Element<T>> &&
						std::is_move_constructible_v<Element<T>>) return PropertyType::List;
					else return PropertyType::None;
				} else return Properties::detail::DeducePropertyType<T>();
			}

			template<class T, class Visitor>
			void VisitItem(Visitor&& visit) {
				VisitMembers<T, true>([&]<auto Member>(const char* name) {
					using V = typename MemberTraits<decltype(Member)>::Value;
					constexpr auto type = Properties::detail::DeducePropertyType<V>();
					if constexpr (!std::is_const_v<V> && type != PropertyType::None)
						visit.template operator()<Member>(name, type);
				});
			}

			template<class T>
			const NativeItemField* ItemFields(uint32_t* count) noexcept {
				try {
					static const auto fields = [] {
						std::vector<NativeItemField> result;
						VisitItem<T>([&]<auto>(const char* name, PropertyType type) { result.push_back({name, type}); });
						return result;
					}();
					*count = static_cast<uint32_t>(fields.size());
					return fields.data();
				} catch (...) { *count = 0; return nullptr; }
			}

			// Match the Inspector's escaped, leading-newline list format, including empty entries.
			inline void Append(std::string& text, const std::string& value) {
				text.push_back('\n');
				for (char c : value) {
					if (c == '\\') text += "\\\\";
					else if (c == '\n') text += "\\n";
					else text += c;
				}
			}

			inline std::vector<std::string> Split(std::string_view text) {
				std::vector<std::string> result;
				if (text.empty()) return result;
				if (text.front() == '\n') text.remove_prefix(1);
				result.emplace_back();
				for (size_t i = 0; i < text.size(); ++i) {
					const char c = text[i];
					if (c == '\n') result.emplace_back();
					else if (c == '\\' && i + 1 < text.size() && (text[i + 1] == 'n' || text[i + 1] == '\\'))
						result.back() += text[++i] == 'n' ? '\n' : '\\';
					else result.back() += c;
				}
				return result;
			}

			template<class T>
			std::string Encode(const T& value) {
				constexpr auto type = FieldType<T>();
				if constexpr (type == PropertyType::EntityRef) return EntityId(value);
				else if constexpr (type == PropertyType::ComponentRef) {
					const auto id = EntityId(value.GetEntity());
					return id.empty() ? id : id + ":" + TargetName<T>();
				} else if constexpr (type == PropertyType::StringList) {
					PropertyValue list;
					list.Type = type;
					list.StringListValue = value;
					return list.ToString();
				} else if constexpr (type == PropertyType::List) {
					std::string text;
					for (const auto& item : value) {
						if constexpr (Properties::detail::DeducePropertyType<Leaf<T>>() != PropertyType::None)
							Append(text, Properties::detail::Box<Leaf<T>>(item).ToString());
						else {
							std::string row;
							VisitItem<Leaf<T>>([&]<auto Member>(const char*, PropertyType) { Append(row, Properties::detail::Box(item.*Member).ToString()); });
							Append(text, row);
						}
					}
					return text;
				} else if constexpr (type == PropertyType::NestedList || type == PropertyType::Dictionary) {
					auto rows = Json::Value::MakeArray();
					for (const auto& item : value) {
						auto row = Json::Value::MakeArray();
						if constexpr (type == PropertyType::Dictionary) {
							row.Append(item.first);
							row.Append(Properties::detail::Box(item.second).ToString());
						} else {
							for (const auto& leaf : item) row.Append(Properties::detail::Box<Leaf<T>>(leaf).ToString());
						}
						rows.Append(std::move(row));
					}
					auto root = Json::Value::MakeObject();
					root.AddMember("version", 1);
					root.AddMember("kind", std::string(ToString(type)));
					root.AddMember("leaf", std::string(ToString(Properties::detail::DeducePropertyType<Leaf<T>>())));
					if constexpr (type == PropertyType::Dictionary) root.AddMember("comparer", "ordinal");
					root.AddMember("items", std::move(rows));
					return ScriptCollectionValue::Encode(std::move(root));
				} else return Properties::detail::Box(value).ToString();
			}

			template<class T>
			bool Decode(std::string_view text, T& value) {
				constexpr auto type = FieldType<T>();
				if constexpr (type == PropertyType::List) {
					for (const auto& row : Split(text)) {
						Leaf<T> item{};
						if constexpr (Properties::detail::DeducePropertyType<Leaf<T>>() != PropertyType::None) {
							if (!Parse(row, item)) return false;
						} else {
							const auto values = Split(row);
							size_t index = 0;
							bool valid = true;
							VisitItem<Leaf<T>>([&]<auto Member>(const char*, PropertyType) {
								if (index >= values.size() || !Parse(values[index++], item.*Member)) valid = false;
							});
							if (!valid || index != values.size()) return false;
						}
						value.push_back(std::move(item));
					}
					return true;
				} else if constexpr (type == PropertyType::NestedList || type == PropertyType::Dictionary) {
					Json::Value root;
					std::string error;
					if (!ScriptCollectionValue::Decode(type, std::string(text), Properties::detail::DeducePropertyType<Leaf<T>>(), root, error)) return false;
					const auto& rows = *root.FindMember("items");
					if (rows.IsNull()) return true;
					for (const auto& row : rows.GetArray()) {
						if constexpr (type == PropertyType::NestedList) {
							if (row.IsNull()) { value.emplace_back(); continue; }
						}
						if (!row.IsArray()) return false;
						const auto& parts = row.GetArray();
						if constexpr (type == PropertyType::Dictionary) {
							Leaf<T> item{};
							if (parts.size() != 2 || !parts[0].IsString() || (!parts[1].IsString() && !parts[1].IsNull()) ||
								!Parse(parts[1].AsStringOr(), item) || !value.emplace(parts[0].AsStringOr(), std::move(item)).second) return false;
						} else {
							auto& list = value.emplace_back();
							for (const auto& part : parts) {
								Leaf<T> item{};
								if ((!part.IsString() && !part.IsNull()) || !Parse(part.AsStringOr(), item)) return false;
								list.push_back(std::move(item));
							}
						}
					}
					return true;
				} else return Parse(text, value);
			}

			template<class Root, auto... Members>
			struct Path {
				template<class Object>
				static decltype(auto) Get(Object& object) { return (object .* ... .* Members); }
				using Member = std::remove_reference_t<decltype(Get(std::declval<Root&>()))>;
				using Value = std::remove_cv_t<Member>;
			};

			template<class Root, auto... Members>
			constexpr NativeScriptField MakePath(const char* name, const char* label) {
				using Access = Path<Root, Members...>;
				using T = typename Access::Value;
				NativeScriptField field;
				field.Name = name;
				field.DisplayName = label ? label : name;
				field.Type = FieldType<T>();
				if constexpr (FieldType<T>() == PropertyType::ComponentRef) field.GetComponentType = &TargetName<T>;
				field.ItemType = Properties::detail::DeducePropertyType<Leaf<T>>();
				field.ReadOnly = std::is_const_v<typename Access::Member>;
				if constexpr (FieldType<T>() == PropertyType::List && Properties::detail::DeducePropertyType<Leaf<T>>() == PropertyType::None)
					field.GetItemFields = &ItemFields<Leaf<T>>;
				field.Get = [](const NativeScript* script, char* buffer, uint32_t capacity) noexcept -> uint32_t {
					try {
						if (!script) return 0;
						const auto text = Encode(Access::Get(*static_cast<const Root*>(script)));
						if (text.size() >= std::numeric_limits<uint32_t>::max()) return 0;
						const auto required = static_cast<uint32_t>(text.size() + 1);
						if (buffer && capacity >= required) std::memcpy(buffer, text.c_str(), required);
						return required;
					} catch (...) { return 0; }
				};
				if constexpr (!std::is_const_v<typename Access::Member>) {
					field.Set = [](NativeScript* script, const char* text, uint32_t length) noexcept -> bool {
						try {
							if (!script || !text) return false;
							const std::string_view encoded(text, length);
							auto& target = Access::Get(*static_cast<Root*>(script));
							if constexpr (FieldType<T>() == PropertyType::EntityRef) return ResolveEntity(*script, encoded, target);
							else if constexpr (FieldType<T>() == PropertyType::ComponentRef) {
								Entity entity = Entity::Null;
								const size_t split = encoded.find(':');
								if (!encoded.empty() && (split == std::string_view::npos || encoded.substr(split + 1) != TargetName<T>())) return false;
								if (!ResolveEntity(*script, encoded.substr(0, split), entity)) return false;
								target = T(entity);
							} else {
								T parsed{};
								if (!Decode(encoded, parsed)) return false;
								target = std::move(parsed);
							}
							return true;
						} catch (...) { return false; }
					};
				}
				using Enum = std::conditional_t<std::is_enum_v<T>, T, Leaf<T>>;
				if constexpr (std::is_enum_v<Enum>) {
					field.GetEnumOption = [](uint32_t index, int64_t* value) noexcept -> const char* {
						constexpr auto entries = magic_enum::enum_entries<Enum>();
						if (index >= entries.size() || !value) return nullptr;
						*value = static_cast<int64_t>(entries[index].first);
						return entries[index].second.data();
					};
				}
				return field;
			}

			struct Catalog {
				std::deque<std::string> Names;
				std::vector<NativeScriptField> Fields;

				template<class Root, class Object = Root, auto... Parents>
				void Add(const std::string& prefix = {}) {
					VisitMembers<Object>([&]<auto Member>(const char* name) {
						using Access = Path<Root, Parents..., Member>;
						using Value = typename Access::Value;
						if constexpr (!std::is_volatile_v<typename Access::Member> && FieldType<Value>() != PropertyType::None) {
							const auto& key = Names.emplace_back(prefix + name);
							auto field = MakePath<Root, Parents..., Member>(key.c_str(), name);
							uint32_t count = 0;
							if (field.GetItemFields) field.GetItemFields(&count);
							if (!field.GetItemFields || count) Fields.push_back(field);
						} else if constexpr (sizeof...(Parents) < 7 && std::is_class_v<Value> && std::is_aggregate_v<Value>) {
							Add<Root, Value, Parents..., Member>(prefix + name + ".");
						}
					});
				}
			};
		}

		inline constexpr NativeScriptField Hide(const char* name) {
			NativeScriptField field;
			field.Name = name;
			return field;
		}

		template<class T>
		const NativeScriptField* Automatic(uint32_t* count) noexcept {
			try {
				static const auto catalog = [] {
					detail::Catalog result;
					result.Add<T>();
					if constexpr (requires { T::FunkeFieldOverrides(); }) {
						for (const auto& field : T::FunkeFieldOverrides()) {
							if (!field.Name) continue;
							auto it = std::find_if(result.Fields.begin(), result.Fields.end(), [&](const auto& f) {
								return std::string_view(f.Name) == field.Name;
							});
							if (field.Type == PropertyType::None) {
								if (it != result.Fields.end()) result.Fields.erase(it);
							} else if (it != result.Fields.end()) *it = field;
							else result.Fields.push_back(field);
						}
					}
					return result;
				}();
				if (count) *count = static_cast<uint32_t>(catalog.Fields.size());
				return catalog.Fields.data();
			} catch (...) { if (count) *count = 0; return nullptr; }
		}

		template<auto Member>
		constexpr NativeScriptField Make(const char* name, const char* displayName = nullptr) {
			using Traits = detail::MemberTraits<decltype(Member)>;
			static_assert(detail::FieldType<std::remove_cv_t<typename Traits::Value>>() != PropertyType::None, "Unsupported native script field type");
			return detail::MakePath<typename Traits::Class, Member>(name, displayName);
		}

		template<auto Member>
		constexpr NativeScriptField Component(const char* name, const char* type, const char* displayName = nullptr) {
			static_assert(std::is_same_v<std::remove_cv_t<typename detail::MemberTraits<decltype(Member)>::Value>, std::string>);
			auto field = Make<Member>(name, displayName);
			field.Type = PropertyType::ComponentRef;
			field.ComponentType = type;
			return field;
		}

		// Store the editor's complete reference text, including prefab and texture-slice qualifiers.
		template<auto Member, PropertyType Type>
		constexpr NativeScriptField Reference(const char* name, const char* displayName = nullptr) {
			using Value = typename detail::MemberTraits<decltype(Member)>::Value;
			static_assert(std::is_same_v<std::remove_cv_t<Value>, std::string>);
			static_assert(Type == PropertyType::EntityRef || Type == PropertyType::PrefabRef || Type == PropertyType::SceneRef
				|| Type == PropertyType::AudioRef || Type == PropertyType::TextureRef || Type == PropertyType::FontRef
				|| Type == PropertyType::AssetRef || Type == PropertyType::Graph);
			auto field = Make<Member>(name, displayName);
			field.Type = Type;
			return field;
		}
	}
}

#define FNK_NATIVE_OVERRIDES(...) \
	static constexpr auto FunkeFieldOverrides() { return std::array{ __VA_ARGS__ }; }
#define FNK_NATIVE_FIELD(ClassName, Member) Funke::NativeFields::Make<&ClassName::Member>(#Member)
#define FNK_NATIVE_FIELDS(...) \
	const Funke::NativeScriptField* GetFields(uint32_t* count) const noexcept override { \
		static constexpr Funke::NativeScriptField fields[] = { __VA_ARGS__ }; \
		if (count) *count = static_cast<uint32_t>(sizeof(fields) / sizeof(fields[0])); \
		return fields; \
	}
