#include "pch.hpp"
#include "Utils/Hash.hpp"
#include "Utils/StringHelper.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cstring>
#include <fstream>
#include <vector>

#if defined(FNK_PLATFORM_WINDOWS) && defined(_MSC_VER)
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

namespace Funke::Hash {

	namespace {
#ifdef BCRYPT_SHA256_ALG_HANDLE
		class NativeSha256 {
		public:
			NativeSha256() {
				if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &m_Handle, nullptr, 0, nullptr, 0, 0) < 0)
					m_Handle = nullptr;
			}
			~NativeSha256() { if (m_Handle) BCryptDestroyHash(m_Handle); }
			NativeSha256(const NativeSha256&) = delete;
			NativeSha256& operator=(const NativeSha256&) = delete;

			explicit operator bool() const { return m_Handle != nullptr; }

			bool Update(const uint8_t* data, size_t size) {
				while (size) {
					const auto chunk = static_cast<ULONG>(std::min<size_t>(size, ULONG_MAX));
					if (BCryptHashData(m_Handle, const_cast<PUCHAR>(data), chunk, 0) < 0) return false;
					size -= chunk;
					data += chunk;
				}
				return true;
			}

			bool Finish(std::array<uint8_t, 32>& digest) {
				return BCryptFinishHash(m_Handle, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0;
			}

		private:
			BCRYPT_HASH_HANDLE m_Handle = nullptr;
		};
#endif

		// Portable FIPS 180-4 fallback, including when a native provider is unavailable.
		class Sha256 {
		public:
			void Update(const uint8_t* data, size_t size) {
				m_TotalBytes += size;
				while (size > 0) {
					const size_t take = std::min(size, m_Block.size() - m_BlockSize);
					std::memcpy(m_Block.data() + m_BlockSize, data, take);
					m_BlockSize += take;
					data += take;
					size -= take;
					if (m_BlockSize == m_Block.size()) {
						Compress(m_Block.data());
						m_BlockSize = 0;
					}
				}
			}

			std::array<uint8_t, 32> Finish() {
				const uint64_t bitLength = m_TotalBytes * 8u;
				const uint8_t pad = 0x80;
				Update(&pad, 1);
				const uint8_t zero = 0;
				while (m_BlockSize != 56) Update(&zero, 1);
				uint8_t lengthBytes[8];
				for (int i = 0; i < 8; ++i) lengthBytes[i] = static_cast<uint8_t>(bitLength >> (56 - 8 * i));
				Update(lengthBytes, sizeof(lengthBytes));

				std::array<uint8_t, 32> digest{};
				for (int i = 0; i < 8; ++i) {
					digest[i * 4 + 0] = static_cast<uint8_t>(m_State[i] >> 24);
					digest[i * 4 + 1] = static_cast<uint8_t>(m_State[i] >> 16);
					digest[i * 4 + 2] = static_cast<uint8_t>(m_State[i] >> 8);
					digest[i * 4 + 3] = static_cast<uint8_t>(m_State[i]);
				}
				return digest;
			}

		private:
			static constexpr uint32_t Rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

			void Compress(const uint8_t* block) {
				static constexpr uint32_t k_Round[64] = {
					0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
					0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
					0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
					0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
					0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
					0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
					0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
					0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
				};

				uint32_t w[64];
				for (int i = 0; i < 16; ++i) {
					w[i] = (uint32_t(block[i * 4]) << 24) | (uint32_t(block[i * 4 + 1]) << 16)
						| (uint32_t(block[i * 4 + 2]) << 8) | uint32_t(block[i * 4 + 3]);
				}
				for (int i = 16; i < 64; ++i) {
					const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
					const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
					w[i] = w[i - 16] + s0 + w[i - 7] + s1;
				}

				uint32_t a = m_State[0], b = m_State[1], c = m_State[2], d = m_State[3];
				uint32_t e = m_State[4], f = m_State[5], g = m_State[6], h = m_State[7];
				for (int i = 0; i < 64; ++i) {
					const uint32_t s1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
					const uint32_t ch = (e & f) ^ (~e & g);
					const uint32_t t1 = h + s1 + ch + k_Round[i] + w[i];
					const uint32_t s0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
					const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
					const uint32_t t2 = s0 + maj;
					h = g; g = f; f = e; e = d + t1;
					d = c; c = b; b = a; a = t1 + t2;
				}
				m_State[0] += a; m_State[1] += b; m_State[2] += c; m_State[3] += d;
				m_State[4] += e; m_State[5] += f; m_State[6] += g; m_State[7] += h;
			}

			std::array<uint32_t, 8> m_State{
				0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
			};
			std::array<uint8_t, 64> m_Block{};
			size_t m_BlockSize = 0;
			uint64_t m_TotalBytes = 0;
		};

		std::string ToHex(const std::array<uint8_t, 32>& digest) {
			static constexpr char k_Hex[] = "0123456789abcdef";
			std::string hex;
			hex.reserve(digest.size() * 2);
			for (uint8_t b : digest) {
				hex.push_back(k_Hex[(b >> 4) & 0xF]);
				hex.push_back(k_Hex[b & 0xF]);
			}
			return hex;
		}
	}

	std::string ToLowerHex(std::string_view s) {
		return StringHelper::ToLower(s);
	}

	bool IsSha256Hex(std::string_view value) {
		return value.size() == 64
			&& std::all_of(value.begin(), value.end(), [](unsigned char c) {
				return std::isxdigit(c) != 0;
			});
	}

	std::string Sha256OfBytes(const void* data, size_t size) {
#ifdef BCRYPT_SHA256_ALG_HANDLE
		if (size >= 256) {
			NativeSha256 native;
			std::array<uint8_t, 32> digest;
			if (native && native.Update(static_cast<const uint8_t*>(data), size) && native.Finish(digest))
				return ToHex(digest);
		}
#endif
		Sha256 hasher;
		hasher.Update(static_cast<const uint8_t*>(data), size);
		return ToHex(hasher.Finish());
	}

	bool Sha256OfFile(const std::filesystem::path& filePath,
		std::string& outHexLower,
		std::string& outError,
		const std::function<bool(size_t)>& onChunk)
	{
		std::ifstream in(filePath, std::ios::binary);
		if (!in.is_open()) { outError = "open failed"; return false; }

		std::vector<uint8_t> buf(64 * 1024);
		auto readChunk = [&]() {
			in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
			return static_cast<size_t>(in.gcount());
		};

		size_t reported = 0;
#ifdef BCRYPT_SHA256_ALG_HANDLE
		if (NativeSha256 native; native) {
			bool valid = true;
			while (const size_t n = readChunk()) {
				if (onChunk && !onChunk(n)) { outError = "canceled"; return false; }
				reported += n;
				if (!native.Update(buf.data(), n)) { valid = false; break; }
			}
			if (in.bad()) { outError = "read failed"; return false; }
			std::array<uint8_t, 32> digest;
			if (valid && native.Finish(digest)) {
				outHexLower = ToHex(digest);
				return true;
			}
			// A provider failure must never return the digest of a partial file.
			in.clear();
			if (!in.seekg(0)) { outError = "rewind failed"; return false; }
		}
#endif
		Sha256 hasher;
		size_t read = 0;
		while (const size_t n = readChunk()) {
			read += n;
			// Bytes the native provider already reported before failing count once.
			const size_t fresh = read > reported ? std::min(n, read - reported) : 0;
			if (onChunk && !onChunk(fresh)) { outError = "canceled"; return false; }
			hasher.Update(buf.data(), n);
		}
		if (in.bad()) { outError = "read failed"; return false; }

		outHexLower = ToHex(hasher.Finish());
		return true;
	}

} // namespace Funke::Hash
