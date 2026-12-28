#pragma once
#include "Core/Export.hpp"

#include <cstdio>
#include <filesystem>
#include <system_error>

namespace Funke {
	// Owns only the sibling it created. Close before handing the path to a streaming writer or child process.
	class StagedFile {
	public:
		explicit StagedFile(const std::filesystem::path& target);
		~StagedFile();
		StagedFile(const StagedFile&) = delete;
		StagedFile& operator=(const StagedFile&) = delete;

		const std::filesystem::path& GetPath() const { return m_Path; }
		void Write(const void* data, size_t size);
		void Close();
		void Publish(const std::filesystem::path& target);

	private:
		std::filesystem::path m_Path;
		std::FILE* m_File = nullptr;
	};

	namespace FileTesting {
		// One-shot, local to the calling thread. Simulates a buffered write failing at close.
		FUNKE_API void FailNextClose();
	}
}
