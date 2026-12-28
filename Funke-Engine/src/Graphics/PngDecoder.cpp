#include "pch.hpp"
#include "Graphics/PngDecoder.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <memory>

#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define FNK_PNG_SSE2
#endif

namespace Funke {

	namespace {
		// ── Inflate ─────────────────────────────────────────────────────────
		// Table entry: bits 0-7 code length, 8-15 kind or number of extra bits, 16-31 value (byte, base, table offset).
		constexpr uint32_t k_Literal = 0x80, k_Special = 0x40, k_SubTable = 0x20, k_ExtraMask = 0x1F;
		constexpr uint32_t k_EndOfBlock = k_Special << 8 | 1u << 16;
		constexpr uint32_t k_Invalid = k_Special << 8;
		constexpr int k_LengthBits = 11, k_DistanceBits = 8, k_MaxCodeBits = 15;
		// Copies may write this far past the end of the output.
		constexpr size_t k_Slack = 32;

		constexpr uint16_t k_LengthBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
		constexpr uint8_t k_LengthExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
		constexpr uint16_t k_DistanceBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
		constexpr uint8_t k_DistanceExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

		uint32_t LengthEntry(int symbol) {
			if (symbol < 256) return k_Literal << 8 | uint32_t(symbol) << 16;
			if (symbol == 256) return k_EndOfBlock;
			if (symbol > 285) return k_Invalid;
			return uint32_t(k_LengthExtra[symbol - 257]) << 8 | uint32_t(k_LengthBase[symbol - 257]) << 16;
		}
		uint32_t DistanceEntry(int symbol) {
			if (symbol > 29) return k_Invalid;
			return uint32_t(k_DistanceExtra[symbol]) << 8 | uint32_t(k_DistanceBase[symbol]) << 16;
		}
		uint32_t SymbolEntry(int symbol) { return uint32_t(symbol) << 16; }

		uint32_t ReverseBits(uint32_t code, int length) {
			uint32_t reversed = 0;
			for (int i = 0; i < length; ++i) reversed |= ((code >> i) & 1) << (length - 1 - i);
			return reversed;
		}

		// Longer codes than `bits` continue in a second table. False when the lengths oversubscribe the code space.
		template <typename Entry>
		bool BuildTable(const uint8_t* lengths, int count, int bits, uint32_t* table, size_t capacity, Entry entryOf) {
			int perLength[k_MaxCodeBits + 1] = {};
			for (int i = 0; i < count; ++i) ++perLength[lengths[i]];
			perLength[0] = 0;
			uint32_t next[k_MaxCodeBits + 2] = {};
			uint32_t code = 0;
			for (int length = 1; length <= k_MaxCodeBits; ++length) {
				next[length] = code;
				code += uint32_t(perLength[length]);
				if (code > (1u << length)) return false;
				code <<= 1;
			}
			const size_t rootSize = size_t(1) << bits;
			std::fill_n(table, rootSize, k_Invalid | 1);
			size_t used = rootSize;

			std::array<uint8_t, size_t(1) << k_LengthBits> subBits{};
			uint32_t assigned[k_MaxCodeBits + 2];
			std::copy(std::begin(next), std::end(next), assigned);
			for (int i = 0; i < count; ++i) {
				const int length = lengths[i];
				if (length == 0) continue;
				const uint32_t reversed = ReverseBits(assigned[length]++, length);
				if (length > bits) {
					uint8_t& sub = subBits[reversed & (rootSize - 1)];
					sub = std::max<uint8_t>(sub, uint8_t(length - bits));
				}
			}
			for (int i = 0; i < count; ++i) {
				const int length = lengths[i];
				if (length == 0) continue;
				const uint32_t reversed = ReverseBits(next[length]++, length);
				if (length <= bits) {
					const uint32_t entry = entryOf(i) | uint32_t(length);
					for (size_t slot = reversed; slot < rootSize; slot += size_t(1) << length) table[slot] = entry;
					continue;
				}
				const size_t root = reversed & (rootSize - 1);
				const int sub = subBits[root];
				if (!((table[root] >> 8) & k_SubTable)) {
					if (used + (size_t(1) << sub) > capacity) return false;
					table[root] = uint32_t(bits) | (k_SubTable | uint32_t(sub)) << 8 | uint32_t(used) << 16;
					std::fill_n(table + used, size_t(1) << sub, k_Invalid | 1);
					used += size_t(1) << sub;
				}
				uint32_t* subTable = table + (table[root] >> 16);
				const uint32_t entry = entryOf(i) | uint32_t(length - bits);
				for (size_t slot = reversed >> bits; slot < (size_t(1) << sub); slot += size_t(1) << (length - bits)) subTable[slot] = entry;
			}
			return true;
		}

		struct BitReader {
			const uint8_t* In;
			const uint8_t* End;
			uint64_t Bits = 0;
			int Count = 0;
			// Zero bits handed out after the end of the data.
			int Overrun = 0;

			// At least 56 bits afterwards.
			void Refill() {
				if (End - In >= 8) {
					uint64_t word;
					std::memcpy(&word, In, 8);
					if constexpr (std::endian::native == std::endian::big) word = Swap(word);
					Bits |= word << Count;
					In += (63 - Count) >> 3;
					Count |= 56;
					return;
				}
				while (Count <= 56) {
					if (In < End) Bits |= uint64_t(*In++) << Count;
					else Overrun += 8;
					Count += 8;
				}
			}
			static uint64_t Swap(uint64_t v) {
				uint64_t r = 0;
				for (int i = 0; i < 8; ++i) r |= ((v >> (i * 8)) & 0xFF) << (56 - i * 8);
				return r;
			}
			uint32_t Peek(int n) const { return uint32_t(Bits & ((uint64_t(1) << n) - 1)); }
			void Skip(int n) { Bits >>= n; Count -= n; }
			uint32_t Take(int n) { const uint32_t v = Peek(n); Skip(n); return v; }
			// More was used than the data holds.
			bool Exhausted() const { return Overrun > Count; }
		};

		struct Tables {
			// Room for the largest second tables a valid code can need.
			std::array<uint32_t, 4096> Length;
			std::array<uint32_t, 2048> Distance;
		};

		bool ReadTables(BitReader& in, Tables& tables) {
			in.Refill();
			const int lengthCount = int(in.Take(5)) + 257, distanceCount = int(in.Take(5)) + 1, codeCount = int(in.Take(4)) + 4;
			static constexpr uint8_t k_Order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			uint8_t codeLengths[19] = {};
			for (int i = 0; i < codeCount; ++i) {
				in.Refill();
				codeLengths[k_Order[i]] = uint8_t(in.Take(3));
			}
			std::array<uint32_t, 128> codes;
			if (!BuildTable(codeLengths, 19, 7, codes.data(), codes.size(), SymbolEntry)) return false;
			uint8_t lengths[288 + 32 + 138] = {};
			const int total = lengthCount + distanceCount;
			for (int i = 0; i < total;) {
				in.Refill();
				const uint32_t entry = codes[in.Peek(7)];
				if ((entry >> 8) & k_Special) return false;
				in.Skip(int(entry & 0xFF));
				const uint32_t symbol = entry >> 16;
				if (symbol < 16) { lengths[i++] = uint8_t(symbol); continue; }
				uint8_t value = 0;
				int repeat;
				if (symbol == 16) {
					if (i == 0) return false;
					value = lengths[i - 1];
					repeat = int(in.Take(2)) + 3;
				}
				else repeat = symbol == 17 ? int(in.Take(3)) + 3 : int(in.Take(7)) + 11;
				if (i + repeat > total || in.Exhausted()) return false;
				std::fill_n(lengths + i, repeat, value);
				i += repeat;
			}
			return !in.Exhausted()
				&& BuildTable(lengths, lengthCount, k_LengthBits, tables.Length.data(), tables.Length.size(), LengthEntry)
				&& BuildTable(lengths + lengthCount, distanceCount, k_DistanceBits, tables.Distance.data(), tables.Distance.size(), DistanceEntry);
		}

		bool FixedTables(Tables& tables) {
			uint8_t lengths[288], distances[32];
			for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			std::fill_n(distances, 32, uint8_t(5));
			return BuildTable(lengths, 288, k_LengthBits, tables.Length.data(), tables.Length.size(), LengthEntry)
				&& BuildTable(distances, 32, k_DistanceBits, tables.Distance.data(), tables.Distance.size(), DistanceEntry);
		}

		// Decodes up to the end of one compressed block. The reader's state lives in locals: writes through `to` could alias it.
		template <bool sliced>
		bool InflateBlock(BitReader& reader, const uint8_t* begin, uint8_t*& position, uint8_t* end,
			const uint32_t* lengthTable, const uint32_t* distanceTable, uint8_t* stop, bool& inBlock) {
			constexpr uint32_t k_LengthMask = (1u << k_LengthBits) - 1, k_DistanceMask = (1u << k_DistanceBits) - 1;
			uint64_t bits = reader.Bits;
			int count = reader.Count;
			const uint8_t* input = reader.In;
			uint8_t* out = position;
			auto refill = [&] {
				if (reader.End - input >= 8) {
					uint64_t word;
					std::memcpy(&word, input, 8);
					if constexpr (std::endian::native == std::endian::big) word = BitReader::Swap(word);
					bits |= word << count;
					input += (63 - count) >> 3;
					count |= 56;
					return;
				}
				while (count <= 56) {
					if (input < reader.End) bits |= uint64_t(*input++) << count;
					else reader.Overrun += 8;
					count += 8;
				}
			};
			auto use = [&](uint32_t n) { bits >>= n; count -= int(n); };
			auto take = [&](uint32_t n) {
				const uint32_t value = uint32_t(bits & ((uint64_t(1) << n) - 1));
				use(n);
				return value;
			};
			while (true) {
				if constexpr (sliced) {
					if (out >= stop && stop < end) break;
				}
				refill();
				uint32_t entry = lengthTable[bits & k_LengthMask];
				// Four short literals fit into one refill.
				if (((entry >> 8) & k_Literal) && end - out >= 4) {
					use(entry & 0xFF);
					*out++ = uint8_t(entry >> 16);
					entry = lengthTable[bits & k_LengthMask];
					if ((entry >> 8) & k_Literal) {
						use(entry & 0xFF);
						*out++ = uint8_t(entry >> 16);
						entry = lengthTable[bits & k_LengthMask];
						if ((entry >> 8) & k_Literal) {
							use(entry & 0xFF);
							*out++ = uint8_t(entry >> 16);
							entry = lengthTable[bits & k_LengthMask];
							if ((entry >> 8) & k_Literal) {
								use(entry & 0xFF);
								*out++ = uint8_t(entry >> 16);
								if (reader.Overrun > count) return false;
								continue;
							}
						}
					}
					refill();
				}
				if ((entry >> 8) & k_SubTable) {
					use(k_LengthBits);
					entry = lengthTable[(entry >> 16) + (bits & ((1u << ((entry >> 8) & k_ExtraMask)) - 1))];
				}
				use(entry & 0xFF);
				const uint32_t kind = entry >> 8 & 0xFF;
				if (reader.Overrun > count) return false;
				if (kind & k_Literal) {
					if (out == end) return false;
					*out++ = uint8_t(entry >> 16);
					continue;
				}
				if (kind & k_Special) {
					if ((entry & ~0xFFu) != k_EndOfBlock) return false;
					inBlock = false;
					break;
				}
				const size_t length = (entry >> 16) + take(kind);
				entry = distanceTable[bits & k_DistanceMask];
				if ((entry >> 8) & k_SubTable) {
					use(k_DistanceBits);
					entry = distanceTable[(entry >> 16) + (bits & ((1u << ((entry >> 8) & k_ExtraMask)) - 1))];
				}
				use(entry & 0xFF);
				const uint32_t extra = entry >> 8 & 0xFF;
				if (extra & k_Special) return false;
				const size_t distance = (entry >> 16) + take(extra);
				if (reader.Overrun > count || distance > size_t(out - begin) || length > size_t(end - out)) return false;
				uint8_t* to = out;
				const uint8_t* from = out - distance;
				out += length;
				if (distance >= 16) {
					do {
						std::memcpy(to, from, 16);
						to += 16;
						from += 16;
					} while (to < out);
				}
				else if (distance == 1) std::memset(to, *from, length);
				else {
					// Write one stretch byte by byte, then repeat it from a whole number of periods back.
					for (int i = 0; i < 8; ++i) to[i] = from[i];
					to += 8;
					from = to - (distance >= 8 ? distance : (8 + distance - 1) / distance * distance);
					while (to < out) {
						std::memcpy(to, from, 8);
						to += 8;
						from += 8;
					}
				}
			}
			reader.Bits = bits;
			reader.Count = count;
			reader.In = input;
			position = out;
			return true;
		}

		// A slice can end inside a compressed block. Preserve its tables and bit
		// position until the end marker. Stored blocks are at most 65535 bytes.
		struct InflateState {
			BitReader Input{};
			std::unique_ptr<Tables> Codes;
			size_t Written = 0;
			bool Last = false;
			bool InBlock = false;

			bool Begin(std::span<const uint8_t> data) {
				if (data.size() < 2 || (data[0] & 15) != 8 || (data[0] * 256 + data[1]) % 31 != 0 || (data[1] & 32)) return false;
				Input = { data.data() + 2, data.data() + data.size() };
				Codes = std::make_unique_for_overwrite<Tables>();
				return true;
			}

			bool Finished() const { return Last && !InBlock; }

			template <bool sliced>
			bool Next(uint8_t* begin, size_t capacity, size_t limit) {
				auto& in = Input;
				auto* out = begin + Written;
				auto* end = begin + capacity;
				if (!InBlock) {
					in.Refill();
					Last = in.Take(1) != 0;
					const uint32_t type = in.Take(2);
					if (type == 3 || in.Exhausted()) return false;
					if (type == 0) {
						in.Skip(in.Count & 7);
						in.Refill();
						const uint32_t length = in.Take(16), inverse = in.Take(16);
						if (length != (~inverse & 0xFFFF) || in.Exhausted() || size_t(end - out) < length) return false;
						// Hand the whole bytes that were read ahead back.
						in.In -= (in.Count - in.Overrun) / 8;
						in.Bits = 0;
						in.Count = in.Overrun = 0;
						if (size_t(in.End - in.In) < length) return false;
						std::memcpy(out, in.In, length);
						in.In += length;
						Written += length;
						return true;
					}
					if (!(type == 1 ? FixedTables(*Codes) : ReadTables(in, *Codes))) return false;
					InBlock = true;
				}
				if (!InflateBlock<sliced>(in, begin, out, end, Codes->Length.data(), Codes->Distance.data(), begin + limit, InBlock)) return false;
				Written = size_t(out - begin);
				return true;
			}
		};

		// Fills `out` with exactly `size` bytes; k_Slack more must be writable.
		bool Inflate(std::span<const uint8_t> data, uint8_t* out, size_t size) {
			InflateState state;
			if (!state.Begin(data)) return false;
			while (!state.Finished()) if (!state.Next<false>(out, size, size)) return false;
			return state.Written == size;
		}

		// ── Row filters ─────────────────────────────────────────────────────
		uint8_t Paeth(int a, int b, int c) {
			// Compare a+b-c to the midpoints between the three predictors.
			const int low = std::min(a, b), high = std::max(a, b);
			const int threshold = 3 * c - a - b;
			return uint8_t(threshold <= low ? high : threshold >= high ? low : c);
		}

#if !defined(FNK_PNG_SSE2)
		// Add four bytes modulo 256 without carries between channels.
		uint32_t AddRgba(uint32_t a, uint32_t b) {
			constexpr uint32_t high = 0x80808080u;
			return ((a & ~high) + (b & ~high)) ^ ((a ^ b) & high);
		}

		void UnfilterRgba(int filter, const uint8_t* row, const uint8_t* above, uint8_t* out, size_t bytes) {
			if (filter == 0) {
				std::memmove(out, row, bytes);
				return;
			}
			if (filter == 4) {
				for (size_t j = 0; j < 4; ++j) out[j] = uint8_t(row[j] + above[j]);
				for (size_t i = 4; i < bytes; i += 4) {
					for (size_t j = i; j < i + 4; ++j) {
						const int a = out[j - 4], b = above[j], c = above[j - 4];
						out[j] = uint8_t(row[j] + Paeth(a, b, c));
					}
				}
				return;
			}
			uint32_t left = 0;
			for (size_t i = 0; i < bytes; i += 4) {
				uint32_t encoded, up;
				std::memcpy(&encoded, row + i, 4);
				std::memcpy(&up, above + i, 4);
				const uint32_t average = (left & up) + (((left ^ up) & 0xfefefefeu) >> 1);
				left = AddRgba(encoded, filter == 1 ? left : filter == 2 ? up : average);
				std::memcpy(out + i, &left, 4);
			}
		}
#else
		__m128i LoadPixel(const uint8_t* p) {
			int32_t v;
			std::memcpy(&v, p, 4);
			return _mm_cvtsi32_si128(v);
		}

		// Reverses the filter and widens to RGBA in one pass. `above` is the finished RGBA row above. Reads one byte
		// past the end of an RGB row; the fourth lane it lands in is overwritten by the alpha and never mixes with the others.
		template <int Channels>
		void UnfilterToRgba(int filter, const uint8_t* row, const uint8_t* above, uint8_t* out, size_t pixels) {
			const __m128i zero = _mm_setzero_si128();
			const __m128i opaque = Channels == 3 ? _mm_cvtsi32_si128(int32_t(0xFF000000u)) : zero;
			auto store = [&](size_t i, __m128i value) {
				const int32_t v = _mm_cvtsi128_si32(_mm_or_si128(value, opaque));
				std::memcpy(out + i * 4, &v, 4);
			};
			__m128i a = zero;
			switch (filter) {
			case 0:
				for (size_t i = 0; i < pixels; ++i) store(i, LoadPixel(row + i * Channels));
				break;
			case 1:
				for (size_t i = 0; i < pixels; ++i) store(i, a = _mm_add_epi8(a, LoadPixel(row + i * Channels)));
				break;
			case 2:
				for (size_t i = 0; i < pixels; ++i) store(i, _mm_add_epi8(LoadPixel(above + i * 4), LoadPixel(row + i * Channels)));
				break;
			case 3:
				for (size_t i = 0; i < pixels; ++i) {
					const __m128i b = LoadPixel(above + i * 4);
					// _mm_avg_epu8 rounds up; PNG rounds down.
					const __m128i average = _mm_sub_epi8(_mm_avg_epu8(a, b), _mm_and_si128(_mm_xor_si128(a, b), _mm_set1_epi8(1)));
					store(i, a = _mm_add_epi8(LoadPixel(row + i * Channels), average));
				}
				break;
			default: {
				__m128i c = zero;
				for (size_t i = 0; i < pixels; ++i) {
					const __m128i b = _mm_unpacklo_epi8(LoadPixel(above + i * 4), zero);
					__m128i pa = _mm_sub_epi16(b, c), pb = _mm_sub_epi16(a, c);
					__m128i pc = _mm_add_epi16(pa, pb);
					pa = _mm_max_epi16(pa, _mm_sub_epi16(zero, pa));
					pb = _mm_max_epi16(pb, _mm_sub_epi16(zero, pb));
					pc = _mm_max_epi16(pc, _mm_sub_epi16(zero, pc));
					const __m128i smallest = _mm_min_epi16(pc, _mm_min_epi16(pa, pb));
					const __m128i isA = _mm_cmpeq_epi16(smallest, pa), isB = _mm_cmpeq_epi16(smallest, pb);
					const __m128i bOrC = _mm_or_si128(_mm_and_si128(isB, b), _mm_andnot_si128(isB, c));
					const __m128i nearest = _mm_or_si128(_mm_and_si128(isA, a), _mm_andnot_si128(isA, bOrC));
					const __m128i value = _mm_add_epi8(LoadPixel(row + i * Channels), _mm_packus_epi16(nearest, nearest));
					store(i, value);
					a = _mm_unpacklo_epi8(value, zero);
					c = b;
				}
			}
			}
		}
		void UnfilterRgba(int filter, const uint8_t* row, const uint8_t* above, uint8_t* out, size_t bytes) {
			if (filter == 0) std::memmove(out, row, bytes);
			else UnfilterToRgba<4>(filter, row, above, out, bytes / 4);
		}
#endif

		// `above` is a row of zeros for the first row.
		bool Unfilter(int filter, uint8_t* row, const uint8_t* above, size_t bytes, int channels) {
			if (filter == 0) return true;
			if (filter > 4) return false;
			if (filter == 2) {
				for (size_t i = 0; i < bytes; ++i) row[i] = uint8_t(row[i] + above[i]);
				return true;
			}
			const size_t step = size_t(channels);
			for (size_t i = 0; i < bytes; ++i) {
				const int a = i >= step ? row[i - step] : 0, b = above[i], c = i >= step ? above[i - step] : 0;
				row[i] = uint8_t(row[i] + (filter == 1 ? a : filter == 3 ? (a + b) >> 1 : Paeth(a, b, c)));
			}
			return true;
		}

		uint32_t ReadBig(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
		constexpr uint32_t Tag(const char (&name)[5]) {
			return uint32_t(uint8_t(name[0])) << 24 | uint32_t(uint8_t(name[1])) << 16 | uint32_t(uint8_t(name[2])) << 8 | uint8_t(name[3]);
		}

		struct PngSource {
			uint32_t w = 0, h = 0;
			int colorType = 0, channels = 0;
			size_t rowBytes = 0, stride = 0;
			std::array<uint8_t, 256 * 4> palette{};
			uint32_t paletteCount = 0;
			std::span<const uint8_t> packed;
			std::vector<std::span<const uint8_t>> parts;
			size_t nextPart = 0;
			std::vector<uint8_t> joined;
			std::vector<uint8_t> zeros;

			bool Parse(std::span<const uint8_t> bytes);
			bool Join(size_t budget);
			bool Restore(uint8_t* rows, uint8_t* rgba, uint32_t first, uint32_t last, bool flipVertical) const;
		};

		bool PngSource::Parse(std::span<const uint8_t> bytes) {
			static constexpr uint8_t k_Signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
			if (bytes.size() < 45 || std::memcmp(bytes.data(), k_Signature, 8) != 0) return false;
			if (ReadBig(bytes.data() + 8) != 13 || ReadBig(bytes.data() + 12) != Tag("IHDR")) return false;
			const uint8_t* header = bytes.data() + 16;
			w = ReadBig(header);
			h = ReadBig(header + 4);
			colorType = header[9];
			if (w == 0 || h == 0 || w > (1u << 24) || h > (1u << 24) || uint64_t(w) * h > (uint64_t(1) << 29)) return false;
			if (header[8] != 8 || header[10] != 0 || header[11] != 0 || header[12] != 0) return false;
			channels = colorType == 0 || colorType == 3 ? 1 : colorType == 2 ? 3 : colorType == 4 ? 2 : colorType == 6 ? 4 : 0;
			if (channels == 0) return false;

			size_t packedSize = 0;
			bool hasData = false;
			bool ended = false;
			for (size_t at = 33; !ended;) {
				if (bytes.size() - at < 12) return false;
				const uint32_t length = ReadBig(bytes.data() + at), tag = ReadBig(bytes.data() + at + 4);
				if (length > bytes.size() - at - 12) return false;
				const auto chunk = bytes.subspan(at + 8, length);
				at += size_t(length) + 12;
				if (tag == Tag("IDAT")) {
					if (colorType == 3 && paletteCount == 0) return false;
					hasData = true;
					if (chunk.empty()) continue;
					if (packed.empty()) packed = chunk;
					else {
						if (parts.empty()) parts.push_back(packed);
						parts.push_back(chunk);
					}
					packedSize += length;
				}
				else if (tag == Tag("PLTE")) {
					if (length > 768 || length % 3 != 0 || hasData) return false;
					paletteCount = length / 3;
					for (uint32_t i = 0; i < paletteCount; ++i) {
						std::memcpy(&palette[i * 4], &chunk[i * 3], 3);
						palette[i * 4 + 3] = 255;
					}
				}
				else if (tag == Tag("tRNS")) {
					// A single transparent colour is rare; stb_image handles it.
					if (colorType != 3 || length > paletteCount || hasData) return false;
					for (uint32_t i = 0; i < length; ++i) palette[i * 4 + 3] = chunk[i];
				}
				else if (tag == Tag("IEND")) ended = true;
				// Unknown chunks a decoder must not ignore, Apple's CgBI among them.
				else if (!(tag & (1u << 29))) return false;
			}
			if (packed.empty()) return false;

			rowBytes = size_t(w) * channels;
			stride = rowBytes + 1;
			// Deflate reaches 1032:1 at best: do not allocate for a header that lies about the size.
			if (stride * h / 1032 > packedSize + 1) return false;
			if (!parts.empty()) joined.reserve(packedSize);
			if (channels >= 3) zeros.resize(size_t(w) * 4);
			return true;
		}

		// A single IDAT already points into the input. Multiple IDATs form one
		// zlib stream, and even a single part can exceed the remaining copy budget.
		bool PngSource::Join(size_t budget) {
			if (parts.empty()) return true;
			while (nextPart < parts.size() && budget) {
				auto& part = parts[nextPart];
				const size_t n = std::min(budget, part.size());
				joined.insert(joined.end(), part.data(), part.data() + n);
				part = part.subspan(n);
				if (part.empty()) ++nextPart;
				budget -= n;
			}
			if (nextPart != parts.size()) return false;
			packed = joined;
			return true;
		}

		bool PngSource::Restore(uint8_t* rows, uint8_t* rgba, uint32_t first, uint32_t last, bool flipVertical) const {
			if (channels == 4) {
				for (uint32_t y = first; y < last; ++y) {
					const uint8_t* row = rows + stride * y;
					const int filter = *row++;
					if (filter > 4) return false;
					uint8_t* out = rgba + size_t(flipVertical ? h - 1 - y : y) * rowBytes;
					const uint8_t* above = y == 0 ? zeros.data() : flipVertical ? out + rowBytes : out - rowBytes;
					UnfilterRgba(filter, row, above, out, rowBytes);
				}
				return true;
			}

			for (uint32_t y = first; y < last; ++y) {
				uint8_t* const row = rows + stride * y + 1;
				unsigned char* out = rgba + size_t(flipVertical ? h - 1 - y : y) * w * 4;
#if defined(FNK_PNG_SSE2)
				if (channels == 3) {
					if (row[-1] > 4) return false;
					const uint8_t* above = y == 0 ? zeros.data() : flipVertical ? out + size_t(w) * 4 : out - size_t(w) * 4;
					UnfilterToRgba<3>(row[-1], row, above, out, w);
					continue;
				}
#endif
				if (!Unfilter(row[-1], row, row - stride, rowBytes, channels)) return false;
				if (channels == 3) {
					for (uint32_t x = 0; x < w; ++x) {
						// Reads one byte of the next pixel, which the alpha then covers.
						std::memcpy(out + size_t(x) * 4, row + size_t(x) * 3, 4);
						out[size_t(x) * 4 + 3] = 255;
					}
				}
				else if (colorType == 3) {
					for (uint32_t x = 0; x < w; ++x) {
						if (row[x] >= paletteCount) return false;
						std::memcpy(out + size_t(x) * 4, &palette[size_t(row[x]) * 4], 4);
					}
				}
				else {
					for (uint32_t x = 0; x < w; ++x) {
						const uint8_t gray = row[size_t(x) * channels];
						unsigned char* px = out + size_t(x) * 4;
						px[0] = px[1] = px[2] = gray;
						px[3] = channels == 2 ? row[size_t(x) * 2 + 1] : 255;
					}
				}
			}
			return true;
		}

		struct CooperativePng final : PngDecodeJob {
			PngSource Source;
			InflateState Stream;
			std::vector<uint8_t> Raw;
			uint32_t NextRow = 0;

			bool Failed() {
				Pixels.clear();
				return true;
			}

			bool Step() override {
				if (!Stream.Codes) {
					if (!Source.Join(256 * 1024)) return false;
					if (!Stream.Begin(Source.packed)) return Failed();
				}
				const auto& png = Source;
				const size_t size = png.stride * png.h;
				const bool compact = png.channels == 4;
				if (!Stream.Finished()) {
					// A back-reference starting before the limit may expand by 258 bytes.
					const size_t limit = std::min(size, Stream.Written + 128 * 1024);
					const size_t capacity = std::min(size, limit + 258);
					auto& buffer = compact ? Pixels : Raw;
					const size_t prefix = compact ? 0 : png.stride;
					buffer.resize(prefix + capacity + k_Slack);
					if (!Stream.Next<true>(buffer.data() + prefix, capacity, limit)) return Failed();
					if (Stream.Finished() && Stream.Written != size) return Failed();
					return false;
				}

				// Deflate can refer to any of the last 32 KiB. Only modify rows once
				// the entire stream has finished, then restore a bounded group at a time.
				const uint32_t rows = std::max(1u, (64u * 1024) / (png.w * 4));
				const uint32_t last = std::min(NextRow + rows, png.h);
				if (!compact) Pixels.resize(size_t(last) * png.w * 4);
				auto* data = compact ? Pixels.data() : Raw.data() + png.stride;
				if (!png.Restore(data, Pixels.data(), NextRow, last, false)) return Failed();
				NextRow = last;
				if (last != png.h) return false;
				Pixels.resize(size_t(png.w) * png.h * 4);
				return true;
			}
		};
	}

	std::unique_ptr<PngDecodeJob> PngDecodeJob::Start(std::span<const uint8_t> bytes, int width, int height) {
		auto job = std::make_unique<CooperativePng>();
		auto& png = job->Source;
		if (!png.Parse(bytes) || int(png.w) != width || int(png.h) != height) return {};
		job->Width = width;
		job->Height = height;
		if (png.channels == 4) job->Pixels.reserve(png.stride * png.h + k_Slack);
		else {
			job->Raw.reserve(png.stride * (png.h + 1) + k_Slack);
			job->Pixels.reserve(size_t(png.w) * png.h * 4);
		}
		return job;
	}

	bool DecodePngFast(std::span<const uint8_t> bytes, bool flipVertical, std::vector<unsigned char>& rgba, int& width, int& height) {
#if defined(__EMSCRIPTEN__)
		// In Wasm, growing the output alongside inflation also helps synchronous
		// loads. Drain the same job here without waiting for another frame.
		if (!flipVertical && bytes.size() >= 24) {
			const uint32_t w = ReadBig(bytes.data() + 16), h = ReadBig(bytes.data() + 20);
			if (uint64_t(w) * h >= PngDecodeJob::MinPixels) {
				auto job = PngDecodeJob::Start(bytes, int(w), int(h));
				if (!job) return false;
				while (!job->Step()) {}
				if (job->Pixels.empty()) return false;
				rgba = std::move(job->Pixels);
				width = job->Width;
				height = job->Height;
				return true;
			}
		}
#endif
		PngSource png;
		if (!png.Parse(bytes) || !png.Join(bytes.size())) return false;
		const size_t size = png.stride * png.h;
		// In unflipped RGBA images each decoded row fits before the next filter byte.
		const bool compact = png.channels == 4 && !flipVertical;
		std::unique_ptr<uint8_t[]> raw;
		if (compact) rgba.resize(size + k_Slack);
		else {
			raw = std::make_unique_for_overwrite<uint8_t[]>(png.stride + size + k_Slack);
			std::memset(raw.get(), 0, png.stride);
		}
		uint8_t* const rows = compact ? rgba.data() : raw.get() + png.stride;
		if (!Inflate(png.packed, rows, size)) return false;
		std::memset(rows + size, 0, k_Slack);
		const size_t pixelBytes = size_t(png.w) * png.h * 4;
		if (!compact) rgba.resize(pixelBytes);
		if (!png.Restore(rows, rgba.data(), 0, png.h, flipVertical)) return false;
		if (compact) rgba.resize(pixelBytes);
		width = int(png.w);
		height = int(png.h);
		return true;
	}

}
