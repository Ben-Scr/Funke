#pragma once

#include <bit>
#include <charconv>
#include <cstdint>
#include <locale>
#include <sstream>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace Funke::CharConv {

	// Locale-independent floating-point parsing. std::from_chars is the fast path; libc++ before 20
	// (Android NDK, older Apple SDKs) has no floating-point overload, so it falls back to a stream
	// imbued with the classic "C" locale (strtod would honor LC_NUMERIC and misread "3.14" in German).
	// libc++ 20+ keeps the overload in the dylib, so Apple marks it unavailable below macOS/iOS 26:
	// a lower deployment target takes the fallback as well.
#if defined(_LIBCPP_VERSION) && (_LIBCPP_VERSION < 200000 \
	|| (defined(_LIBCPP_AVAILABILITY_HAS_FROM_CHARS_FLOATING_POINT) && !_LIBCPP_AVAILABILITY_HAS_FROM_CHARS_FLOATING_POINT))
	#define FUNKE_CHARCONV_STREAM_FLOAT 1
#else
	#define FUNKE_CHARCONV_STREAM_FLOAT 0
#endif

	namespace Detail {
		// Plain decimals as files store them, several times faster than std::from_chars. A mantissa up to 2^53 and a power
		// of ten up to 10^22 are exact doubles, so one division or multiplication rounds correctly (Clinger's fast path).
		// False: not such a number, or a tie when narrowing to float; the caller takes the general parser.
		template <typename T>
		inline bool ParseSimpleFloat(const char* first, const char* last, T& value, const char*& end) {
			static constexpr double k_Powers[] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12,
				1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
			const char* p = first;
			const bool negative = p != last && *p == '-';
			if (negative) ++p;
			uint64_t mantissa = 0;
			int digits = 0;
			int exponent = 0;
			const auto readDigits = [&](int step) {
				for (; p != last && static_cast<unsigned char>(*p - '0') < 10; ++p) {
					mantissa = mantissa * 10 + static_cast<uint64_t>(*p - '0');
					++digits;
					exponent += step;
				}
			};
			readDigits(0);
			if (p != last && *p == '.') {
				++p;
				readDigits(-1);
			}
			// 19 digits always fit 64 bits; leading zeros only make this give up early.
			if (digits == 0 || digits > 19 || mantissa > (1ull << 53)) return false;
			if (p != last && (*p == 'e' || *p == 'E')) {
				const char* e = p + 1;
				const bool negativeExponent = e != last && *e == '-';
				if (e != last && (*e == '-' || *e == '+')) ++e;
				int written = 0;
				const char* const exponentDigits = e;
				for (; e != last && e - exponentDigits < 4 && static_cast<unsigned char>(*e - '0') < 10; ++e) written = written * 10 + (*e - '0');
				if (e == exponentDigits || (e != last && static_cast<unsigned char>(*e - '0') < 10)) return false;
				exponent += negativeExponent ? -written : written;
				p = e;
			}
			if (exponent < -22 || exponent > 22) return false;
			double result = static_cast<double>(mantissa);
			if (exponent < 0) result /= k_Powers[-exponent];
			else result *= k_Powers[exponent];
			if constexpr (std::is_same_v<T, float>) {
				// Rounding twice differs from rounding once only when the double lies exactly between two floats.
				if ((std::bit_cast<uint64_t>(result) & 0x1fffffffull) == 0x10000000ull) return false;
				if (result != 0.0 && (result < 1e-37 || result > 1e38)) return false;
			}
			value = static_cast<T>(negative ? -result : result);
			end = p;
			return true;
		}
	}

	template <typename T>
	inline std::from_chars_result ParseFloat(const char* first, const char* last, T& value) {
		if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double>) {
			if (const char* end; Detail::ParseSimpleFloat(first, last, value, end)) return { end, std::errc{} };
		}
#if FUNKE_CHARCONV_STREAM_FLOAT
		std::istringstream stream(std::string(first, last));
		stream.imbue(std::locale::classic());
		T parsed{};
		stream >> parsed;
		if (stream.fail()) return { first, std::errc::invalid_argument };
		const std::streamoff consumed = stream.eof() ? (last - first) : static_cast<std::streamoff>(stream.tellg());
		value = parsed;
		return { first + consumed, std::errc{} };
#else
		return std::from_chars(first, last, value);
#endif
	}

}
