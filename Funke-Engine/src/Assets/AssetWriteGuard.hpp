#pragma once

#include "Assets/AssetRegistry.hpp"
#include "Serialization/File.hpp"

namespace Funke {
	// Keep the previous pair until all later writes in the operation have succeeded.
	class AssetWriteGuard {
	public:
		explicit AssetWriteGuard(const std::string& path)
			: m_Asset{ path }, m_Meta{ AssetRegistry::GetMetaPath(path) } {
			m_Ready = m_Asset.Capture() && m_Meta.Capture() && (m_Asset.Existed || !m_Meta.Existed);
		}
		AssetWriteGuard(const AssetWriteGuard&) = delete;
		AssetWriteGuard& operator=(const AssetWriteGuard&) = delete;

		bool Ready() const { return m_Ready; }
		void Written() { m_Written = true; }
		void Commit() { m_Written = false; }

		~AssetWriteGuard() {
			if (!m_Written) return;
			try {
				const bool asset = m_Asset.Restore();
				const bool meta = m_Meta.Restore();
				if (!asset || !meta)
					FNK_CORE_ERROR_TAG("Assets", "Could not roll back '{}'", m_Asset.PathName);
				if (!asset || !meta || !AssetRegistry::RestorePathsIncremental({ m_Asset.PathName }))
					AssetRegistry::MarkDirty();
			} catch (...) {
				AssetRegistry::MarkDirty();
				FNK_CORE_ERROR_TAG("Assets", "Exception rolling back '{}'", m_Asset.PathName);
			}
		}

	private:
		struct Snapshot {
			std::string PathName;
			std::vector<uint8_t> Bytes;
			bool Existed = false;

			bool Capture() {
				const auto path = Path::FromUtf8(PathName);
				std::error_code ec;
				const auto status = std::filesystem::symlink_status(path, ec);
				if (status.type() == std::filesystem::file_type::not_found) return true;
				if (ec || !std::filesystem::is_regular_file(status)) return false;
				Existed = true;
				const auto size = std::filesystem::file_size(path, ec);
				if (ec) return false;
				Bytes = File::ReadAllBytes(PathName);
				return Bytes.size() == size;
			}

			bool Restore() const {
				if (Existed) {
					if (File::Exists(PathName) && File::ReadAllBytes(PathName) == Bytes) return true;
					return File::WriteAllBytes(PathName, Bytes);
				}
				std::error_code ec;
				const auto path = Path::FromUtf8(PathName);
				const auto status = std::filesystem::symlink_status(path, ec);
				if (status.type() == std::filesystem::file_type::not_found) return true;
				if (ec || !std::filesystem::is_regular_file(status)) return false;
				std::filesystem::remove(path, ec);
				return !ec;
			}
		};
		Snapshot m_Asset, m_Meta;
		bool m_Ready = false, m_Written = false;
	};
}
