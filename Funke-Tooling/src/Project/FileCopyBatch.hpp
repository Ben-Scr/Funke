#pragma once

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <future>
#include <thread>
#include <utility>
#include <vector>

namespace Funke {

	// For distinct destination files in a staging tree. The caller creates directories
	// and finishes the batch before reading or rewriting any of the copied files.
	class FileCopyBatch {
	public:
		using ErrorHandler = std::function<void(const std::filesystem::path&, const std::error_code&)>;

		explicit FileCopyBatch(ErrorHandler onError = {}) : m_OnError(std::move(onError)) {}

		// Copy a staging tree with a single bounded queue across all subdirectories.
		static void CopyDirectory(const std::filesystem::path& source, const std::filesystem::path& destination,
			std::filesystem::copy_options options = std::filesystem::copy_options::none) {
			FileCopyBatch batch;
			batch.m_Options = options;
			if (destination.has_parent_path()) std::filesystem::create_directories(destination.parent_path());
			batch.QueueDirectory(source, destination);
			batch.Flush();
		}

		void Add(const std::filesystem::path& source, const std::filesystem::path& destination) {
			m_Files.push_back({ source, destination, {} });
			if (m_Files.size() == 512) Flush();
		}

		void Flush() {
			if (m_Files.empty()) return;
			// Include the calling thread. Bound both queued paths and concurrent I/O.
			const size_t workers = std::min<size_t>({ 4, std::max(1u, std::thread::hardware_concurrency()),
				1 + m_Files.size() / 32 });
			std::atomic<size_t> next = 0;
			auto copy = [&] {
				for (;;) {
					const auto i = next.fetch_add(1, std::memory_order_relaxed);
					if (i >= m_Files.size()) break;
					auto& file = m_Files[i];
					std::filesystem::copy_file(file.Source, file.Destination,
						m_Options, file.Error);
				}
			};
			std::vector<std::future<void>> tasks;
			for (size_t i = 1; i < workers; ++i) tasks.push_back(std::async(copy));
			copy();
			for (auto& task : tasks) task.get();

			// Report on the caller in traversal order, including best-effort duplication warnings.
			for (const auto& file : m_Files) {
				if (!file.Error) continue;
				if (m_OnError) m_OnError(file.Source, file.Error);
				else throw std::filesystem::filesystem_error("Could not copy file", file.Source, file.Destination, file.Error);
			}
			m_Files.clear();
		}

	private:
		void QueueDirectory(const std::filesystem::path& source, const std::filesystem::path& destination) {
			std::filesystem::create_directory(destination, source);
			for (const auto& entry : std::filesystem::directory_iterator(source)) {
				const auto target = destination / entry.path().filename();
				if (entry.is_directory()) QueueDirectory(entry.path(), target);
				else Add(entry.path(), target);
			}
		}

		std::filesystem::copy_options m_Options = std::filesystem::copy_options::overwrite_existing;
		struct FilePair {
			std::filesystem::path Source;
			std::filesystem::path Destination;
			std::error_code Error;
		};
		ErrorHandler m_OnError;
		std::vector<FilePair> m_Files;
	};

}
