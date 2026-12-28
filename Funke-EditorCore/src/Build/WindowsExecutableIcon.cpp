#include "pch.hpp"
#include "Build/WindowsExecutableIcon.hpp"
#include "Serialization/Path.hpp"

#ifdef FNK_PLATFORM_WINDOWS
#include "Graphics/ImageData.hpp"
#include "Graphics/ImageProcessing.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <unordered_set>

#include <stb_image_write.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace Funke::GameBuilder::WindowsExecutableIcon {
	namespace {
	}

	// Multi-size ICO so Explorer, taskbar and title bar each get a crisp image instead of scaling one.
	// Entries below 256 are 32-bit DIBs ([BITMAPINFOHEADER, biHeight=2*H][BGRA bottom-up][zero AND mask]); 256 is PNG-compressed.
	std::string BuildIcoBytesFromImage(const ImageData& source, std::vector<std::uint8_t>& outIcoBytes)
	{
#pragma pack(push, 1)
		struct IconDirHdr {
			std::uint16_t Reserved;
			std::uint16_t Type;
			std::uint16_t Count;
		};
		struct IcoEntryHdr {
			std::uint8_t Width;
			std::uint8_t Height;
			std::uint8_t ColorCount;
			std::uint8_t Reserved;
			std::uint16_t Planes;
			std::uint16_t BitCount;
			std::uint32_t BytesInRes;
			std::uint32_t ImageOffset;
		};
		struct BitmapInfoHdr {
			std::uint32_t biSize;
			std::int32_t  biWidth;
			std::int32_t  biHeight;
			std::uint16_t biPlanes;
			std::uint16_t biBitCount;
			std::uint32_t biCompression;
			std::uint32_t biSizeImage;
			std::int32_t  biXPelsPerMeter;
			std::int32_t  biYPelsPerMeter;
			std::uint32_t biClrUsed;
			std::uint32_t biClrImportant;
		};
#pragma pack(pop)
		constexpr int k_Sizes[] = { 16, 20, 24, 32, 40, 48, 64, 96, 128, 256 };

		std::vector<std::vector<std::uint8_t>> payloads;
		for (int size : k_Sizes) {
			std::unique_ptr<ImageData> image = ImageProcessing::FitSquare(source, size);
			if (!image) return "failed to resample icon to " + std::to_string(size) + "px";

			std::vector<std::uint8_t> payload;
			if (size == 256) {
				const auto append = [](void* context, void* data, int length) {
					auto* out = static_cast<std::vector<std::uint8_t>*>(context);
					out->insert(out->end(), static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + length);
				};
				if (!stbi_write_png_to_func(append, &payload, size, size, 4, image->Pixels, size * 4)) {
					return "failed to encode 256px icon";
				}
			}
			else {
				const std::uint32_t pixelBytes = static_cast<std::uint32_t>(size) * size * 4u;
				// AND mask: 1 bit per pixel, rows padded to 4 bytes; all zero = "use the alpha channel".
				const std::uint32_t maskBytes = ((static_cast<std::uint32_t>(size) + 31u) / 32u) * 4u * size;
				payload.assign(sizeof(BitmapInfoHdr) + pixelBytes + maskBytes, 0);
				BitmapInfoHdr bih{};
				bih.biSize = sizeof(BitmapInfoHdr);
				bih.biWidth = size;
				bih.biHeight = size * 2;
				bih.biPlanes = 1;
				bih.biBitCount = 32;
				bih.biSizeImage = pixelBytes + maskBytes;
				std::memcpy(payload.data(), &bih, sizeof(bih));
				std::uint8_t* dst = payload.data() + sizeof(BitmapInfoHdr);
				for (int y = 0; y < size; ++y) {
					const std::uint8_t* srcRow = image->Pixels + static_cast<size_t>(size - 1 - y) * size * 4;
					std::uint8_t* dstRow = dst + static_cast<size_t>(y) * size * 4;
					for (int x = 0; x < size; ++x) {
						dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
						dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
						dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
						dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
					}
				}
			}
			payloads.push_back(std::move(payload));
		}

		const std::size_t headerBytes = sizeof(IconDirHdr) + payloads.size() * sizeof(IcoEntryHdr);
		outIcoBytes.assign(headerBytes, 0);
		IconDirHdr dir{ 0, 1, static_cast<std::uint16_t>(payloads.size()) };
		std::memcpy(outIcoBytes.data(), &dir, sizeof(dir));
		for (std::size_t i = 0; i < payloads.size(); ++i) {
			IcoEntryHdr entry{};
			entry.Width = static_cast<std::uint8_t>(k_Sizes[i] == 256 ? 0 : k_Sizes[i]);
			entry.Height = entry.Width;
			entry.Planes = 1;
			entry.BitCount = 32;
			entry.BytesInRes = static_cast<std::uint32_t>(payloads[i].size());
			entry.ImageOffset = static_cast<std::uint32_t>(outIcoBytes.size());
			std::memcpy(outIcoBytes.data() + sizeof(IconDirHdr) + i * sizeof(IcoEntryHdr), &entry, sizeof(entry));
			outIcoBytes.insert(outIcoBytes.end(), payloads[i].begin(), payloads[i].end());
		}
		return std::string{};
	}


	namespace {
	}

	// Read an existing .ico file straight into a byte vector. Used when
	// the user supplied a real .ico (no decode/re-encode needed).
	std::string ReadIcoFileBytes(const std::filesystem::path& icoPath,
		std::vector<std::uint8_t>& outIcoBytes)
	{
		std::ifstream in(icoPath, std::ios::binary);
		if (!in) return "open .ico failed";
		outIcoBytes.assign((std::istreambuf_iterator<char>(in)),
			std::istreambuf_iterator<char>());
		return std::string{};
	}


	namespace {
		struct ExistingResName {
			bool IsNumeric = false;
			WORD NumericId = 0;
			std::string StringName;
		};

		std::vector<ExistingResName> EnumerateExistingResources(
			const std::string& exePath, WORD resType, std::string& outError)
		{
			std::vector<ExistingResName> out;
			HMODULE hMod = ::LoadLibraryExW(Path::FromUtf8(exePath).c_str(), nullptr,
				LOAD_LIBRARY_AS_DATAFILE);
			if (!hMod) {
				const DWORD err = ::GetLastError();
				outError = "LoadLibraryEx failed (error " +
					std::to_string(err) + ")";
				return out;
			}
			struct Ctx { std::vector<ExistingResName>* List; };
			Ctx ctx{ &out };
			auto cb = [](HMODULE, LPCSTR, LPSTR lpName, LONG_PTR lParam) -> BOOL {
				auto* c = reinterpret_cast<Ctx*>(lParam);
				ExistingResName r{};
				if ((reinterpret_cast<ULONG_PTR>(lpName) >> 16) == 0) {
					r.IsNumeric = true;
					r.NumericId = static_cast<WORD>(reinterpret_cast<ULONG_PTR>(lpName) & 0xFFFF);
				}
				else {
					r.IsNumeric = false;
					r.StringName = lpName;
				}
				c->List->push_back(std::move(r));
				return TRUE;
			};
			if (!::EnumResourceNamesA(hMod, MAKEINTRESOURCEA(resType),
				cb, reinterpret_cast<LONG_PTR>(&ctx)))
			{
				const DWORD err = ::GetLastError();
				// ERROR_RESOURCE_TYPE_NOT_FOUND (1813) just means the .exe
				// has no resources of this type — return an empty list.
				if (err != ERROR_RESOURCE_TYPE_NOT_FOUND
					&& err != ERROR_RESOURCE_DATA_NOT_FOUND)
				{
					outError = "EnumResourceNames failed (error " +
						std::to_string(err) + ")";
				}
			}
			::FreeLibrary(hMod);
			return out;
		}

		// Retries up to 6 times on error 1359/32/33 and BeginUpdateResource failures — AV/Explorer hold the
		// freshly copied exe open transiently; polling fixes the race without permanently failing the Build.
		std::string EmbedIconIntoExecutableOnce(const std::string& exePath,
			const std::vector<std::uint8_t>& icoBytes);
	}

	std::string EmbedIconIntoExecutable(const std::string& exePath,
		const std::vector<std::uint8_t>& icoBytes)
	{
		constexpr int k_MaxAttempts = 6;
		constexpr int k_BaseDelayMs = 150;
		std::string lastErr;
		for (int attempt = 0; attempt < k_MaxAttempts; ++attempt) {
			lastErr = EmbedIconIntoExecutableOnce(exePath, icoBytes);
			if (lastErr.empty()) return {};
			// Only retry on the well-known transient failure modes;
			// other errors (malformed .ico, ico-out-of-bounds, etc.)
			// won't fix themselves with a delay.
			const bool transient = lastErr.find("error 1359") != std::string::npos
				|| lastErr.find("error 32") != std::string::npos       // ERROR_SHARING_VIOLATION
				|| lastErr.find("error 33") != std::string::npos       // ERROR_LOCK_VIOLATION
				|| lastErr.find("BeginUpdateResource") != std::string::npos;
			if (!transient) return lastErr;
			::Sleep(static_cast<DWORD>(k_BaseDelayMs * (attempt + 1)));
		}
		return lastErr.empty() ? std::string("icon embed retry exhausted") : lastErr;
	}


	namespace {
		std::string EmbedIconIntoExecutableOnce(const std::string& exePath,
			const std::vector<std::uint8_t>& icoBytes)
		{
#pragma pack(push, 1)
			struct IconDir {
				std::uint16_t Reserved;
				std::uint16_t Type;
				std::uint16_t Count;
			};
			struct IcoEntry {
				std::uint8_t Width;
				std::uint8_t Height;
				std::uint8_t ColorCount;
				std::uint8_t Reserved;
				std::uint16_t Planes;
				std::uint16_t BitCount;
				std::uint32_t BytesInRes;
				std::uint32_t ImageOffset;
			};
			// RT_GROUP_ICON wire format: trailing field is a 16-bit resource ID (not a 32-bit offset), so 14 bytes/entry; pack to avoid loader-rejected padding.
			struct GroupEntry {
				std::uint8_t Width;
				std::uint8_t Height;
				std::uint8_t ColorCount;
				std::uint8_t Reserved;
				std::uint16_t Planes;
				std::uint16_t BitCount;
				std::uint32_t BytesInRes;
				std::uint16_t Id;
			};
#pragma pack(pop)

			if (icoBytes.size() < sizeof(IconDir)) return "ico too small";

			IconDir dir{};
			std::memcpy(&dir, icoBytes.data(), sizeof(dir));
			if (dir.Type != 1 || dir.Count == 0) return "not a .ico";

			const std::size_t entriesEnd = sizeof(IconDir)
				+ static_cast<std::size_t>(dir.Count) * sizeof(IcoEntry);
			if (icoBytes.size() < entriesEnd) return "ico header truncated";

			std::vector<IcoEntry> entries(dir.Count);
			std::memcpy(entries.data(), icoBytes.data() + sizeof(IconDir),
				entries.size() * sizeof(IcoEntry));

			// Snapshot pre-existing icon ids BEFORE opening the update handle
			// (LoadLibraryEx + UpdateResource on the same file have to be
			// sequential). We only need these to choose fresh RT_ICON ids.
			std::string enumErr;
			std::vector<ExistingResName> existingIcons =
				EnumerateExistingResources(exePath, 3 /*RT_ICON*/, enumErr);
			if (!enumErr.empty()) return enumErr;

			HANDLE hUpdate = ::BeginUpdateResourceW(Path::FromUtf8(exePath).c_str(), FALSE);
			if (!hUpdate) {
				return "BeginUpdateResource failed (error " +
					std::to_string(::GetLastError()) + ")";
			}

			// Avoid the delete-then-add pattern: updating without deleting is more reliable on freshly copied exes.
			std::unordered_set<WORD> usedIconIds;
			for (const ExistingResName& r : existingIcons) {
				if (r.IsNumeric) usedIconIds.insert(r.NumericId);
			}
			std::uint32_t nextIconId = 256;
			std::vector<GroupEntry> groupEntries(dir.Count);
			for (std::size_t i = 0; i < entries.size(); ++i) {
				const IcoEntry& e = entries[i];
				if (static_cast<std::uint64_t>(e.ImageOffset) + e.BytesInRes > icoBytes.size()) {
					::EndUpdateResourceA(hUpdate, TRUE);
					return "ico entry out of bounds";
				}
				while (nextIconId <= 0xFFFFu
					&& usedIconIds.find(static_cast<WORD>(nextIconId)) != usedIconIds.end())
				{
					++nextIconId;
				}
				if (nextIconId > 0xFFFFu) {
					::EndUpdateResourceA(hUpdate, TRUE);
					return "too many icon resources";
				}
				const WORD iconId = static_cast<WORD>(nextIconId++);
				usedIconIds.insert(iconId);
				// Use MAKEINTRESOURCEA (not RT_ICON macro): RT_ICON expands to WIDE under UNICODE, mismatching UpdateResourceA's LPCSTR.
				if (!::UpdateResourceA(hUpdate,
					MAKEINTRESOURCEA(3),
					MAKEINTRESOURCEA(iconId),
					MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
					const_cast<std::uint8_t*>(icoBytes.data()) + e.ImageOffset,
					e.BytesInRes))
				{
					const DWORD err = ::GetLastError();
					::EndUpdateResourceA(hUpdate, TRUE);
					return "UpdateResource(RT_ICON) failed (error " +
						std::to_string(err) + ")";
				}
				groupEntries[i] = GroupEntry{
					e.Width, e.Height, e.ColorCount, e.Reserved,
					e.Planes, e.BitCount, e.BytesInRes, iconId,
				};
			}

			std::vector<std::uint8_t> groupBlob(sizeof(IconDir)
				+ groupEntries.size() * sizeof(GroupEntry));
			std::memcpy(groupBlob.data(), &dir, sizeof(IconDir));
			std::memcpy(groupBlob.data() + sizeof(IconDir),
				groupEntries.data(),
				groupEntries.size() * sizeof(GroupEntry));

			// Group ID 1 matches Funke-Runtime/icon.rc. Overwriting that group
			// makes the runtime point at the fresh icon resources above.
			if (!::UpdateResourceA(hUpdate,
				MAKEINTRESOURCEA(14),
				MAKEINTRESOURCEA(1),
				MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
				groupBlob.data(),
				static_cast<DWORD>(groupBlob.size())))
			{
				const DWORD err = ::GetLastError();
				::EndUpdateResourceA(hUpdate, TRUE);
				return "UpdateResource(RT_GROUP_ICON) failed (error " +
					std::to_string(err) + ")";
			}

			if (!::EndUpdateResourceA(hUpdate, FALSE)) {
				return "EndUpdateResource failed (error " +
					std::to_string(::GetLastError()) + ")";
			}
			return std::string{};
		}
	}
}
#endif
