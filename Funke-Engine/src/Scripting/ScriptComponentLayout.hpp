#pragma once
#include "Scene/ComponentInfo.hpp"
#include "Core/UUID.hpp"
#include "Collections/Color.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <string>
#include <type_traits>
#include <vector>

namespace Funke {

	// Field-level layout contracts for the Funke.Native C# mirrors of built-in components.
	// Each path names the managed field it must match, so C# rejects a mirror that drifted.
	struct ScriptComponentLayoutAccess {
		template <typename T>
		static const char* PrimitiveType() {
			if constexpr (std::is_enum_v<T>) return PrimitiveType<std::underlying_type_t<T>>();
			else if constexpr (std::is_pointer_v<T>) return "ptr";
			else if constexpr (std::is_same_v<T, bool>) return "bool";
			else if constexpr (std::is_same_v<T, float>) return "f32";
			else if constexpr (std::is_same_v<T, double>) return "f64";
			else if constexpr (std::is_same_v<T, int8_t>) return "i8";
			else if constexpr (std::is_same_v<T, uint8_t>) return "u8";
			else if constexpr (std::is_same_v<T, int16_t>) return "i16";
			else if constexpr (std::is_same_v<T, uint16_t>) return "u16";
			else if constexpr (std::is_same_v<T, int32_t>) return "i32";
			else if constexpr (std::is_same_v<T, uint32_t>) return "u32";
			else if constexpr (std::is_same_v<T, int64_t>) return "i64";
			else if constexpr (std::is_same_v<T, uint64_t> || std::is_same_v<T, UUID>) return "u64";
			else return "unsupported";
		}

		template <typename C, typename F>
		static size_t OffsetOf(const C& component, const F& field) {
			return static_cast<size_t>(reinterpret_cast<const char*>(&field) - reinterpret_cast<const char*>(&component));
		}

		template <typename C, typename F>
		static void Add(std::vector<ComponentLayoutField>& fields, const C& component, const F& field, const std::string& path) {
			fields.push_back({ path, PrimitiveType<F>(), OffsetOf(component, field), sizeof(F) });
		}

		// glm vectors map to Funke.Vector2/3/4 (fields X, Y, Z, W).
		template <typename C, glm::length_t N, typename T, glm::qualifier Q>
		static void Add(std::vector<ComponentLayoutField>& fields, const C& component, const glm::vec<N, T, Q>& v, const std::string& path) {
			static constexpr const char* k_Axes[] = { ".X", ".Y", ".Z", ".W" };
			for (glm::length_t i = 0; i < N; ++i) Add(fields, component, v[i], path + k_Axes[i]);
		}

		// glm::mat4 maps to a C# struct of four Vector4 columns C0..C3.
		template <typename C>
		static void Add(std::vector<ComponentLayoutField>& fields, const C& component, const glm::mat4& m, const std::string& path) {
			for (int c = 0; c < 4; ++c) Add(fields, component, m[c], path + ".C" + std::to_string(c));
		}

		// glm::quat maps to Funke.Quaternion (X, Y, Z, W); glm stores it as x, y, z, w.
		template <typename C>
		static void Add(std::vector<ComponentLayoutField>& fields, const C& component, const glm::quat& q, const std::string& path) {
			Add(fields, component, q.x, path + ".X");
			Add(fields, component, q.y, path + ".Y");
			Add(fields, component, q.z, path + ".Z");
			Add(fields, component, q.w, path + ".W");
		}

		template <typename C>
		static void Add(std::vector<ComponentLayoutField>& fields, const C& component, const Color& color, const std::string& path) {
			Add(fields, component, color.r, path + ".R");
			Add(fields, component, color.g, path + ".G");
			Add(fields, component, color.b, path + ".B");
			Add(fields, component, color.a, path + ".A");
		}

		// Fills the contract for a built-in component with a C# mirror; leaves `fields` empty otherwise.
		static void BuiltIn(const ComponentInfo& info, std::vector<ComponentLayoutField>& fields, size_t& size);
	};

}
