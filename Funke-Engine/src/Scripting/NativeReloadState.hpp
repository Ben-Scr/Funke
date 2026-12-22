#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

namespace Funke {

	namespace Detail {
		template <typename T> struct ReloadVector : std::false_type {};
		template <typename T, typename A> struct ReloadVector<std::vector<T, A>> : std::bool_constant<!std::is_same_v<T, bool>> { using Item = T; };

		template <typename T>
		inline constexpr bool k_ReloadPlain = std::is_trivially_copyable_v<T> && !std::is_pointer_v<T> && !std::is_member_pointer_v<T>
			&& !std::is_reference_v<T> && !std::is_same_v<T, std::string_view>;
	}

	// Named values that one native script hands from the old build to the new one. Everything is copied: the library that
	// wrote the values is gone when they are read, so never store pointers, not even inside a struct.
	class NativeReloadState {
	public:
		// Strings, plain values, plain structs and vectors of them.
		template <typename T>
		void Set(std::string key, const T& value) {
			Entry entry{ TypeOf<T>(), {} };
			if constexpr (std::is_convertible_v<const T&, std::string_view>) {
				const std::string_view text = value;
				entry.Bytes.assign(text.data(), text.size());
			}
			else if constexpr (Detail::ReloadVector<T>::value) {
				static_assert(Detail::k_ReloadPlain<typename Detail::ReloadVector<T>::Item>, "NativeReloadState stores vectors of plain values only");
				if (!value.empty()) entry.Bytes.assign(reinterpret_cast<const char*>(value.data()), value.size() * sizeof(value[0]));
			}
			else {
				static_assert(Detail::k_ReloadPlain<T>, "NativeReloadState stores plain values, strings and vectors of plain values; no pointers");
				entry.Bytes.assign(reinterpret_cast<const char*>(&value), sizeof(T));
			}
			m_Entries.insert_or_assign(std::move(key), std::move(entry));
		}

		// False, with value unchanged, when the key is missing or was stored with another type or size.
		template <typename T>
		bool TryGet(std::string_view key, T& value) {
			const auto it = m_Entries.find(key);
			if (it == m_Entries.end() || it->second.Type != TypeOf<T>()) return false;
			const std::string& bytes = it->second.Bytes;
			if constexpr (std::is_same_v<T, std::string>) value = bytes;
			else if constexpr (Detail::ReloadVector<T>::value) {
				value.resize(bytes.size() / sizeof(typename Detail::ReloadVector<T>::Item));
				if (!bytes.empty()) std::memcpy(value.data(), bytes.data(), bytes.size());
			}
			else {
				static_assert(Detail::k_ReloadPlain<T>, "NativeReloadState reads plain values, strings and vectors of plain values");
				std::memcpy(&value, bytes.data(), sizeof(T));
			}
			it->second.Read = true;
			return true;
		}

		bool IsEmpty() const { return m_Entries.empty(); }
		// Keys no TryGet accepted, for the host's report after a restore.
		std::string GetUnreadKeys() const {
			std::string keys;
			for (const auto& [key, entry] : m_Entries) {
				if (!entry.Read) keys += (keys.empty() ? "" : ", ") + key;
			}
			return keys;
		}

		uint32_t Version = 0;

	private:
		struct Entry {
			std::string Type, Bytes;
			bool Read = false;
		};

		// The size is part of the type: a struct whose layout changed is rejected instead of read shifted.
		template <typename T>
		static std::string TypeOf() {
			if constexpr (std::is_convertible_v<const T&, std::string_view>) return "string";
			else if constexpr (Detail::ReloadVector<T>::value) {
				using Item = typename Detail::ReloadVector<T>::Item;
				return "vector:" + std::string(typeid(Item).name()) + ":" + std::to_string(sizeof(Item));
			}
			else return std::string(typeid(T).name()) + ":" + std::to_string(sizeof(T));
		}

		std::map<std::string, Entry, std::less<>> m_Entries;
	};

} // namespace Funke
