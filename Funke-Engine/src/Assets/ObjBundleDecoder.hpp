#pragma once
#include <charconv>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace Funke::ObjBundle {
	// Compressed OBJ bundle payload. A Zstd frame holds the OBJ1 or COL1 header, original comment
	// and planar integers. Restore the exact text before the normal bundle checksum.
	inline constexpr std::uint32_t Codec = 3;
	inline constexpr std::uint64_t MaxText = 32ull << 20;
	inline constexpr std::uint64_t MaxFrame = 64ull << 20;

	inline bool Decode(std::span<const std::uint8_t> data, std::span<std::uint8_t> output) {
		if (data.size() < 28 || data.size() > MaxFrame || output.empty() || output.size() > MaxText) return false;
		const bool collision = std::memcmp(data.data(), "COL1", 4) == 0;
		if (!collision && std::memcmp(data.data(), "OBJ1", 4) != 0) return false;
		auto word = [&](size_t offset, size_t stride = 1) {
			return std::uint32_t(data[offset]) | (std::uint32_t(data[offset + stride]) << 8)
				| (std::uint32_t(data[offset + 2 * stride]) << 16) | (std::uint32_t(data[offset + 3 * stride]) << 24);
		};
		const size_t header = word(4);
		const size_t positions = word(8), uvs = word(12), normals = word(16), faces = word(20);
		const auto compact = word(24);
		if (header > data.size() - 28 || header > output.size() || compact > 1 || !positions || !faces
			|| (collision && (uvs || normals))) return false;
		std::memcpy(output.data(), data.data() + 28, header);
		data = data.subspan(28 + header);
		char* cursor = reinterpret_cast<char*>(output.data()) + header;
		char* end = cursor + (output.size() - header);
		auto put = [&](char ch) {
			if (cursor == end) return false;
			*cursor++ = ch;
			return true;
		};
		auto integer = [&](std::uint32_t value) {
			auto result = std::to_chars(cursor, end, value);
			cursor = result.ptr;
			return result.ec == std::errc{};
		};
		// Values are zigzag-coded deltas per component, except for absolute normals.
		// Accumulate unsigned so that even a corrupt delta cannot overflow signed arithmetic.
		auto value = [&](size_t row, size_t count, size_t column, std::uint32_t previous) {
			const auto code = word(column * 4 * count + row, count);
			return previous + ((code >> 1) ^ (0u - (code & 1u)));
		};
		auto attributes = [&](std::string_view tag, size_t count, size_t columns, unsigned scale) {
			if (count > data.size() / (columns * 4)) return false;
			std::uint32_t last[3]{};
			for (size_t i = 0; i < count; ++i) {
				for (char ch : tag) if (!put(ch)) return false;
				for (size_t j = 0; j < columns; ++j) {
					if (!put(' ')) return false;
					auto v = value(i, count, j, last[j]);
					if (tag != "vn") last[j] = v;
					if (v >> 31) {
						if (!put('-')) return false;
						v = 0u - v;
						if (collision && v == 100000001u) v = 0;
					}
					if (!integer(v / scale)) return false;
					unsigned fraction = v % scale;
					if (!fraction && !collision) continue;
					if (!put('.')) return false;
					for (unsigned place = scale / 10; place; place /= 10) {
						if (!put(static_cast<char>('0' + fraction / place))) return false;
						fraction %= place;
						if (!fraction && (!collision || compact)) break;
					}
				}
				if (!put('\n')) return false;
			}
			data = data.subspan(count * columns * 4);
			return true;
		};
		if (!attributes("v", positions, 3, collision ? (compact ? 100 : 1000) : (compact ? 1000 : 10000))
			|| !attributes("vt", uvs, 2, 10000) || !attributes("vn", normals, 3, 1000)) return false;

		// COL1 has triangles with only position indices. OBJ1 stores a corner count per face.
		if (faces > data.size() / 12) return false;
		auto lengths = data.first(collision ? 0 : faces);
		data = data.subspan(lengths.size());
		size_t corners = collision ? faces * 3 : 0;
		for (auto length : lengths) {
			if (length < 3 || length > 12) return false;
			corners += length;
		}
		const size_t columns = collision ? 1 : 3;
		if (data.size() != corners * columns * 4) return false;
		std::uint32_t last[3]{};
		size_t row = 0;
		for (size_t i = 0; i < faces; ++i) {
			if (!put('f')) return false;
			const auto length = collision ? 3 : lengths[i];
			for (int k = 0; k < length; ++k, ++row) {
				for (size_t j = 0; j < columns; ++j) {
					last[j] = value(row, corners, j, last[j]);
					if (!put(j ? '/' : ' ') || !integer(last[j])) return false;
				}
			}
			if (!put('\n')) return false;
		}
		return cursor == end;
	}
}
