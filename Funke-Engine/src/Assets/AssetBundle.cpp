#include "pch.hpp"
#include "Assets/AssetBundle.hpp"
#include "Assets/ObjBundleDecoder.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/StagedFile.hpp"
#include "../../../vendor/zstd/zstd.h"

#define LZ4LIB_VISIBILITY
#include "../../../vendor/lz4/lz4.c"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <fstream>
#include <future>
#include <thread>
#include <memory>
#include <mutex>
#include <string_view>
#if defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Funke {
	namespace {
		constexpr std::array<char, 8> k_Magic = { 'F', 'N', 'K', 'B', 'N', 'D', 'L', '1' };
		constexpr std::uint64_t k_HeaderSize = 20;
		constexpr std::uint64_t k_MiB = 1024ull * 1024ull;
		constexpr std::uint64_t k_MaxEntrySize = 256ull * k_MiB;
		constexpr std::uint64_t k_MaxBundleDecodedSize = 4ull * 1024ull * k_MiB;
		constexpr std::uint64_t k_MaxUnrestrictedCompressionSize = 1ull * k_MiB;
		constexpr std::uint64_t k_MaxCompressionRatio = 1024;
		constexpr std::uint64_t k_MaxInFlightReadBytes = 512ull * k_MiB;
		struct MountedBundle {
			std::string Root;
			std::filesystem::path NativeRoot;
			std::shared_ptr<const AssetBundle> Bundle;

			// Both views point into the immutable bundle. Search by normalized key but return original spelling.
			struct FilePath {
				std::string_view Key;
				std::string_view Original;
			};
			std::vector<FilePath> Files;

			auto LowerBound(std::string_view prefix) const {
				return std::lower_bound(Files.begin(), Files.end(), prefix,
					[](const FilePath& file, std::string_view value) { return file.Key < value; });
			}
		};
		using MountList = std::vector<MountedBundle>;
		std::mutex g_MountMutex;
		std::shared_ptr<const MountList> g_Mounts;
		std::atomic<std::uint64_t> g_MountGeneration{ 0 };
		std::mutex g_ReadBudgetMutex;
		std::condition_variable g_ReadBudgetChanged;
		std::uint64_t g_InFlightReadBytes = 0;

		bool CompressionRatioAllowed(std::uint64_t decodedSize, std::uint64_t storedSize) {
			if (storedSize == 0) return false;
			if (decodedSize <= k_MaxUnrestrictedCompressionSize) return true;
			const auto wholeRatio = decodedSize / storedSize;
			return wholeRatio < k_MaxCompressionRatio
				|| (wholeRatio == k_MaxCompressionRatio && decodedSize % storedSize == 0);
		}

		class ReadBudgetReservation {
		public:
			explicit ReadBudgetReservation(std::uint64_t bytes) : m_Bytes(bytes) {
				std::unique_lock lock(g_ReadBudgetMutex);
				g_ReadBudgetChanged.wait(lock, [bytes] {
					return bytes <= k_MaxInFlightReadBytes - g_InFlightReadBytes;
				});
				g_InFlightReadBytes += bytes;
			}
			~ReadBudgetReservation() {
				{
					std::lock_guard lock(g_ReadBudgetMutex);
					g_InFlightReadBytes -= m_Bytes;
				}
				g_ReadBudgetChanged.notify_all();
			}
			ReadBudgetReservation(const ReadBudgetReservation&) = delete;
			ReadBudgetReservation& operator=(const ReadBudgetReservation&) = delete;
		private:
			std::uint64_t m_Bytes;
		};

		std::string Key(std::string path) {
			std::replace(path.begin(), path.end(), '\\', '/');
#ifdef FNK_PLATFORM_WINDOWS
			std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) {
				return static_cast<char>(std::tolower(c));
			});
#endif
			return path;
		}

		std::string AbsoluteKey(const std::filesystem::path& path, const MountList& mounts = {}) {
			// A packaged game normally has Assets.fbundle and no Assets directory. For a direct
			// descendant of that canonical root there are no further links to resolve. Recheck
			// the root so a loose overlay added after mounting takes the normal path again.
			for (const auto& mount : mounts) {
				const auto& root = mount.NativeRoot.native();
				const auto& input = path.native();
				if (input.size() <= root.size() || input[root.size()] != std::filesystem::path::preferred_separator
					|| !input.starts_with(root) || path.lexically_normal() != path) continue;
				std::error_code ec;
				if (std::filesystem::symlink_status(mount.NativeRoot, ec).type() == std::filesystem::file_type::not_found) {
					auto key = Key(Path::ToGenericUtf8(path));
					while (key.size() > 1 && key.back() == '/') key.pop_back();
					return key;
				}
			}
			auto key = Key(Path::ToGenericUtf8(Path::CanonicalIdentity(path)));
			while (key.size() > 1 && key.back() == '/') key.pop_back();
			return key;
		}

		bool SafeName(const std::string& name) {
			if (name.empty() || name.size() > 4096) return false;
			// Bundle paths are slash-separated UTF-8. Validate components without constructing a
			// filesystem path for every part of every entry in the index.
			size_t start = 0;
			bool ascii = true;
			for (size_t i = 0; i <= name.size(); ++i) {
				if (i < name.size() && name[i] != '/') {
					if (name[i] == '\\' || name[i] == ':' || name[i] == '\0') return false;
					ascii &= static_cast<unsigned char>(name[i]) < 128;
					continue;
				}
				const auto part = std::string_view(name).substr(start, i - start);
				if (part.empty() || part == "." || part == "..") return false;
				start = i + 1;
			}
			// Preserve the native path conversion check for non-ASCII names.
			if (!ascii) (void)Path::FromUtf8(name);
			return true;
		}

		template<typename T> void WriteNumber(std::ostream& out, T value) {
			std::array<char, sizeof(T)> data;
			for (size_t i = 0; i < sizeof(T); ++i) data[i] = static_cast<char>(value >> (i * 8));
			out.write(data.data(), data.size());
		}
		// Read adjacent little-endian fields together, without relying on native struct padding.
		template<typename... Fields> bool ReadNumbers(std::istream& in, Fields&... fields) {
			std::array<unsigned char, (sizeof(Fields) + ...)> data;
			if (!in.read(reinterpret_cast<char*>(data.data()), data.size())) return false;
			size_t offset = 0;
			auto decode = [&]<typename T>(T& value) {
				value = 0;
				for (size_t i = 0; i < sizeof(T); ++i) value |= static_cast<T>(data[offset++]) << (i * 8);
			};
			(decode(fields), ...);
			return true;
		}

		// Bundle builds also run in standalone tools without an engine job system.
		template<typename Work> void ProcessBatch(size_t count, Work work) {
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
			for (size_t i = 0; i < count; ++i) work(i);
#else
			const auto workers = std::min<size_t>({ count, 4, std::max(1u, std::thread::hardware_concurrency()) });
			std::atomic<size_t> next{ 0 };
			auto run = [&] {
				for (;;) {
					const auto i = next.fetch_add(1, std::memory_order_relaxed);
					if (i >= count) return;
					work(i);
				}
			};
			std::vector<std::future<void>> tasks;
			for (size_t i = 1; i < workers; ++i) tasks.push_back(std::async(std::launch::async, run));
			run();
			for (auto& task : tasks) task.get();
#endif
		}

		std::uint64_t Checksum(const std::vector<std::uint8_t>& bytes) {
			std::uint64_t hash = 14695981039346656037ull;
			for (const auto byte : bytes) { hash ^= byte; hash *= 1099511628211ull; }
			return hash;
		}
		std::shared_ptr<const MountList> Mounts() {
			std::lock_guard lock(g_MountMutex);
			return g_Mounts;
		}
		std::pair<std::shared_ptr<const AssetBundle>, std::string> Find(const std::filesystem::path& path) {
			const auto mounts = Mounts();
			if (!mounts || path.empty()) return {};
			const auto key = AbsoluteKey(path, *mounts);
			for (const auto& mount : *mounts) {
				if (key.starts_with(mount.Root)) {
					auto relative = key.substr(mount.Root.size());
					if (mount.Bundle->Contains(relative)) return { mount.Bundle, std::move(relative) };
				}
			}
			return {};
		}
	}

	const char* AssetBundle::CompressionName(AssetBundleCompression compression) {
		switch (compression) {
		case AssetBundleCompression::None: return "None";
		case AssetBundleCompression::LZ4: return "LZ4";
		case AssetBundleCompression::Zstd: return "Zstd";
		default: return "Unknown";
		}
	}

	bool AssetBundle::Write(const std::filesystem::path& root, const std::filesystem::path& destination,
		const std::vector<std::filesystem::path>& relativeFiles, bool compress, std::string& error) {
		return Write(root, destination, relativeFiles, compress ? AssetBundleCompression::LZ4 : AssetBundleCompression::None, error);
	}

	bool AssetBundle::Write(const std::filesystem::path& root, const std::filesystem::path& destination,
		const std::vector<std::filesystem::path>& relativeFiles, AssetBundleCompression compression, std::string& error) {
		error.clear();
		if (compression != AssetBundleCompression::None && compression != AssetBundleCompression::LZ4
			&& compression != AssetBundleCompression::Zstd) {
			error = "Unsupported asset bundle compression";
			return false;
		}
		try {
			std::vector<std::string> names;
			for (const auto& file : relativeFiles) {
				auto name = Path::ToGenericUtf8(file);
				if (!SafeName(name)) throw std::runtime_error("Unsafe bundle path: " + name);
				names.push_back(std::move(name));
			}
			std::sort(names.begin(), names.end());
			if (names.size() > 1000000) throw std::runtime_error("Too many bundle entries");
			std::unordered_map<std::string, bool> unique;
			StagedFile temporary(destination);
			temporary.Close();
			std::ofstream out(temporary.GetPath(), std::ios::binary | std::ios::trunc);
			out.exceptions(std::ios::badbit | std::ios::failbit);
			out.write(k_Magic.data(), k_Magic.size());
			WriteNumber(out, static_cast<std::uint32_t>(names.size()));
			WriteNumber(out, std::uint64_t{0});
			std::vector<Entry> entries;
			entries.reserve(names.size());
			const auto canonicalRoot = names.empty() ? std::filesystem::path{} : std::filesystem::canonical(root);
			std::uint64_t totalDecodedSize = 0;
			struct Source {
				std::filesystem::path File;
				std::vector<std::uint8_t> Data;
			};
			auto prepare = [&](Entry& entry, Source& source) {
				const auto& name = entry.Path;
				const auto size = entry.Size;
				auto& bytes = source.Data;
				bytes.resize(static_cast<size_t>(size));
				std::ifstream in(source.File, std::ios::binary);
				if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
					throw std::runtime_error("Could not read bundle source: " + name);
				entry.Checksum = Checksum(bytes);
				std::vector<std::uint8_t> packed;
				size_t packedSize = 0;
				if (compression == AssetBundleCompression::LZ4 && !bytes.empty()) {
					packed.resize(static_cast<size_t>(LZ4_compressBound(static_cast<int>(size))));
					const int result = LZ4_compress_default(reinterpret_cast<const char*>(bytes.data()), reinterpret_cast<char*>(packed.data()),
						static_cast<int>(size), static_cast<int>(packed.size()));
					if (result <= 0) throw std::runtime_error("Could not compress bundle source: " + name);
					packedSize = static_cast<size_t>(result);
				} else if (compression == AssetBundleCompression::Zstd && !bytes.empty()) {
					packed.resize(ZSTD_compressBound(bytes.size()));
					packedSize = ZSTD_compress(packed.data(), packed.size(), bytes.data(), bytes.size(), 3);
					if (ZSTD_isError(packedSize))
						throw std::runtime_error("Could not compress bundle source: " + name + ": " + ZSTD_getErrorName(packedSize));
				}
				if (packedSize > 0 && static_cast<std::uint64_t>(packedSize) < size
					&& CompressionRatioAllowed(size, packedSize)) {
					entry.Codec = static_cast<std::uint32_t>(compression);
					packed.resize(packedSize);
					bytes = std::move(packed);
				}
				entry.StoredSize = bytes.size();
			};

			// Limit both the number of pending paths and the input bytes being compressed.
			// Entries above the byte budget run alone, as in the serial writer.
			constexpr size_t k_BatchFiles = 256;
			constexpr std::uint64_t k_BatchBytes = 32 * k_MiB;
			for (size_t base = 0; base < names.size(); base += k_BatchFiles) {
				const size_t count = std::min(k_BatchFiles, names.size() - base);
				std::vector<Source> sources(count);
				for (size_t i = 0; i < count; ++i) {
					auto& name = names[base + i];
					if (!unique.emplace(Key(name), true).second) throw std::runtime_error("Duplicate bundle path: " + name);
					entries.emplace_back().Path = std::move(name);
				}
				ProcessBatch(count, [&](size_t i) {
					auto& entry = entries[base + i];
					auto& file = sources[i].File;
					file = std::filesystem::canonical(root / Path::FromUtf8(entry.Path));
					if (!SafeName(Path::ToGenericUtf8(file.lexically_relative(canonicalRoot))))
						throw std::runtime_error("Bundle source leaves the content root: " + entry.Path);
					entry.Size = std::filesystem::file_size(file);
					if (entry.Size > k_MaxEntrySize) throw std::runtime_error("Bundle entry exceeds 256 MiB: " + entry.Path);
				});
				for (size_t begin = 0; begin < count;) {
					size_t end = begin;
					std::uint64_t batchBytes = 0;
					do {
						batchBytes += entries[base + end++].Size;
					} while (end < count && batchBytes + entries[base + end].Size <= k_BatchBytes);
					if (batchBytes > k_MaxBundleDecodedSize - totalDecodedSize)
						throw std::runtime_error("Bundle decoded size exceeds 4 GiB");
					totalDecodedSize += batchBytes;
					ProcessBatch(end - begin, [&](size_t offset) {
						const size_t i = begin + offset;
						prepare(entries[base + i], sources[i]);
					});
					// Only the writer touches the stream. Offsets and output stay in sorted path order.
					for (size_t i = begin; i < end; ++i) {
						auto& entry = entries[base + i];
						entry.Offset = static_cast<std::uint64_t>(out.tellp());
						auto data = std::move(sources[i].Data);
						if (!data.empty()) out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
					}
					begin = end;
				}
			}
			const auto indexOffset = static_cast<std::uint64_t>(out.tellp());
			for (const auto& entry : entries) {
				WriteNumber(out, static_cast<std::uint32_t>(entry.Path.size()));
				out.write(entry.Path.data(), entry.Path.size());
				WriteNumber(out, entry.Offset);
				WriteNumber(out, entry.Size);
				WriteNumber(out, entry.StoredSize);
				WriteNumber(out, entry.Checksum);
				WriteNumber(out, entry.Codec);
			}
			out.seekp(12);
			WriteNumber(out, indexOffset);
			out.close();
			temporary.Publish(destination);
			return true;
		} catch (const std::exception& ex) {
			error = ex.what();
			return false;
		}
	}

	bool AssetBundle::Open(const std::filesystem::path& path, std::string& error) {
		m_Entries.clear();
		m_Path.clear();
		error.clear();
		try {
			const auto fileSize = std::filesystem::file_size(path);
			std::ifstream in(path, std::ios::binary);
			std::array<char, 8> magic{};
			std::uint32_t count = 0;
			std::uint64_t indexOffset = 0;
			if (!in.read(magic.data(), magic.size()) || magic != k_Magic
				|| !ReadNumbers(in, count, indexOffset)
				|| indexOffset < k_HeaderSize || indexOffset > fileSize || count > 1000000
				|| count > (fileSize - indexOffset) / 41) throw std::runtime_error("Invalid asset bundle header");
			in.seekg(static_cast<std::streamoff>(indexOffset));
			m_Entries.reserve(std::min<std::uint32_t>(count, 100000));
			std::uint64_t nextOffset = k_HeaderSize;
			std::uint64_t totalDecodedSize = 0;
			for (std::uint32_t i = 0; i < count; ++i) {
				Entry entry;
				std::uint32_t length = 0;
				if (!ReadNumbers(in, length) || length == 0 || length > 4096) throw std::runtime_error("Invalid bundle path length");
				entry.Path.resize(length);
				if (!in.read(entry.Path.data(), length) || !SafeName(entry.Path)
					|| !ReadNumbers(in, entry.Offset, entry.Size, entry.StoredSize, entry.Checksum, entry.Codec)
					|| entry.Offset != nextOffset || entry.Offset > indexOffset || entry.StoredSize > indexOffset - entry.Offset
					|| entry.Size > k_MaxEntrySize || entry.Size > k_MaxBundleDecodedSize - totalDecodedSize
					|| entry.Codec > ObjBundle::Codec
					|| (entry.Codec == ObjBundle::Codec && (entry.Size > ObjBundle::MaxText || !entry.Path.ends_with(".obj")))
					|| (entry.Codec == 0 && entry.StoredSize != entry.Size)
					|| (entry.Codec != 0 && (entry.StoredSize == 0 || entry.StoredSize >= entry.Size
						|| !CompressionRatioAllowed(entry.Size, entry.StoredSize))))
					throw std::runtime_error("Invalid bundle entry");
				totalDecodedSize += entry.Size;
				nextOffset += entry.StoredSize;
				auto key = Key(entry.Path);
				if (!m_Entries.emplace(std::move(key), std::move(entry)).second) throw std::runtime_error("Duplicate bundle entry");
			}
			if (nextOffset != indexOffset || in.peek() != std::char_traits<char>::eof())
				throw std::runtime_error("Invalid bundle index size");
			m_Path = path;
			m_WriteTime = std::filesystem::last_write_time(path);
			return true;
		} catch (const std::exception& ex) {
			error = ex.what();
			m_Entries.clear();
			m_Path.clear();
			return false;
		}
	}

	bool AssetBundle::Read(const std::string& relativePath, std::vector<std::uint8_t>& bytes, std::string& error) const {
		bytes.clear();
		error.clear();
		try {
			const auto found = m_Entries.find(Key(relativePath));
			if (found == m_Entries.end()) throw std::runtime_error("Asset is not in the bundle");
			const auto& entry = found->second;
			auto readBytes = entry.Codec == 0 ? entry.Size : entry.Size + entry.StoredSize;
			if (entry.Codec == ObjBundle::Codec) readBytes += ObjBundle::MaxFrame;
			ReadBudgetReservation reservation(readBytes);
			std::vector<std::uint8_t> stored(static_cast<size_t>(entry.StoredSize));
#if defined(__EMSCRIPTEN__)
			// A buffered stream reads past the entry and may synchronously download the next level.
			const int fd = open(m_Path.c_str(), O_RDONLY);
			if (fd < 0) throw std::runtime_error("Could not open asset bundle");
			const auto count = pread(fd, stored.data(), stored.size(), static_cast<off_t>(entry.Offset));
			close(fd);
			if (count != static_cast<ssize_t>(stored.size()))
#else
			std::ifstream in(m_Path, std::ios::binary);
			in.seekg(static_cast<std::streamoff>(entry.Offset));
			if (!in.read(reinterpret_cast<char*>(stored.data()), static_cast<std::streamsize>(stored.size())))
#endif
				throw std::runtime_error("Could not read bundle payload");
			if (entry.Codec == 0) bytes = std::move(stored);
			else {
				bytes.resize(static_cast<size_t>(entry.Size));
				if (entry.Codec == static_cast<std::uint32_t>(AssetBundleCompression::LZ4)) {
					if (LZ4_decompress_safe(reinterpret_cast<const char*>(stored.data()), reinterpret_cast<char*>(bytes.data()),
						static_cast<int>(stored.size()), static_cast<int>(bytes.size())) != static_cast<int>(bytes.size()))
						throw std::runtime_error("Invalid LZ4 bundle payload");
				} else if (entry.Codec == ObjBundle::Codec) {
					const auto length = ZSTD_getFrameContentSize(stored.data(), stored.size());
					if (length < 28 || length > ObjBundle::MaxFrame || !CompressionRatioAllowed(length, entry.StoredSize))
						throw std::runtime_error("Invalid OBJ bundle frame");
					std::vector<std::uint8_t> frame(static_cast<size_t>(length));
					if (ZSTD_decompress(frame.data(), frame.size(), stored.data(), stored.size()) != frame.size()
						|| !ObjBundle::Decode(frame, bytes)) throw std::runtime_error("Invalid OBJ bundle payload");
				} else {
					const auto size = ZSTD_decompress(bytes.data(), bytes.size(), stored.data(), stored.size());
					if (ZSTD_isError(size) || size != bytes.size()) throw std::runtime_error("Invalid Zstandard bundle payload");
				}
			}
			if (Checksum(bytes) != entry.Checksum) throw std::runtime_error("Bundle payload checksum mismatch");
			return true;
		} catch (const std::exception& ex) {
			error = ex.what();
			bytes.clear();
			return false;
		}
	}

	bool AssetBundle::Contains(const std::string& relativePath) const { return m_Entries.contains(Key(relativePath)); }
	std::vector<std::string> AssetBundle::Files() const {
		std::vector<std::string> paths;
		paths.reserve(m_Entries.size());
		for (const auto& [key, entry] : m_Entries) paths.push_back(entry.Path);
		std::sort(paths.begin(), paths.end());
		return paths;
	}

	bool AssetBundle::MountProject(const std::filesystem::path& root, std::string& error) {
		auto mounts = std::make_shared<MountList>();
		error.clear();
		try {
			for (const char* folder : { "Assets", "FunkeAssets" }) {
				const auto archive = root / (std::string(folder) + ".fbundle");
				if (!std::filesystem::exists(archive)) continue;
				auto bundle = std::make_shared<AssetBundle>();
				if (!bundle->Open(archive, error)) throw std::runtime_error(Path::ToUtf8(archive) + ": " + error);
				auto& mount = mounts->emplace_back();
				mount.NativeRoot = Path::CanonicalIdentity(root / folder);
				mount.Root = AbsoluteKey(root / folder) + "/";
				mount.Bundle = std::move(bundle);
				mount.Files.reserve(mount.Bundle->m_Entries.size());
				for (const auto& [key, entry] : mount.Bundle->m_Entries)
					mount.Files.push_back({ key, entry.Path });
				std::sort(mount.Files.begin(), mount.Files.end(),
					[](const auto& a, const auto& b) { return a.Key < b.Key; });
			}
			std::lock_guard lock(g_MountMutex);
			g_Mounts = mounts->empty() ? nullptr : std::move(mounts);
			g_MountGeneration.fetch_add(1, std::memory_order_relaxed);
			return true;
		} catch (const std::exception& ex) {
			error = ex.what();
			UnmountAll();
			return false;
		}
	}
	void AssetBundle::UnmountAll() {
		std::lock_guard lock(g_MountMutex);
		g_Mounts.reset();
		g_MountGeneration.fetch_add(1, std::memory_order_relaxed);
	}
	std::uint64_t AssetBundle::MountGeneration() { return g_MountGeneration.load(std::memory_order_relaxed); }
	bool AssetBundle::ContainsMounted(const std::filesystem::path& path) { return Find(path).first != nullptr; }
	bool AssetBundle::IsMountedDirectory(const std::filesystem::path& path) {
		const auto mounts = Mounts();
		if (!mounts || path.empty()) return false;
		const auto key = AbsoluteKey(path, *mounts) + "/";
		for (const auto& mount : *mounts) {
			if (key == mount.Root) return true;
			if (!key.starts_with(mount.Root)) continue;
			const auto prefix = std::string_view(key).substr(mount.Root.size());
			const auto first = mount.LowerBound(prefix);
			if (first != mount.Files.end() && first->Key.starts_with(prefix)) return true;
		}
		return false;
	}
	std::vector<std::filesystem::path> AssetBundle::ListMounted(const std::filesystem::path& directory, bool recursive) {
		const auto mounts = Mounts();
		if (!mounts || directory.empty()) return {};
		const auto prefix = AbsoluteKey(directory, *mounts) + "/";
		std::vector<std::filesystem::path> files;
		for (const auto& mount : *mounts) {
			// Recursive queries can start above a mount, e.g. at the project root.
			std::string_view relative;
			if (prefix.starts_with(mount.Root)) relative = std::string_view(prefix).substr(mount.Root.size());
			else if (!recursive || !mount.Root.starts_with(prefix)) continue;

			for (auto it = mount.LowerBound(relative); it != mount.Files.end() && it->Key.starts_with(relative); ++it) {
				if (recursive || it->Key.find('/', relative.size()) == std::string_view::npos)
					files.push_back(mount.NativeRoot / Path::FromUtf8(it->Original));
			}
		}
		std::sort(files.begin(), files.end());
		return files;
	}
	bool AssetBundle::ReadMounted(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes) {
		const auto [bundle, relative] = Find(path);
		if (!bundle) return false;
		std::string error;
		if (!bundle->Read(relative, bytes, error)) FNK_CORE_ERROR_TAG("Assets", "Bundle read failed for '{}': {}", Path::ToUtf8(path), error);
		return true;
	}
	bool AssetBundle::GetMountedStamp(const std::filesystem::path& path, std::uintmax_t& size,
		std::filesystem::file_time_type& writeTime) {
		const auto [bundle, relative] = Find(path);
		if (!bundle) return false;
		size = bundle->m_Entries.at(Key(relative)).Size;
		writeTime = bundle->m_WriteTime;
		return true;
	}
}
