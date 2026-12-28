#pragma once

#include "Serialization/FileStamp.hpp"
#include "Serialization/IncrementalObjectReader.hpp"

#include <fstream>

namespace Funke {
	// Keep the bytes and the parser together. A binary reader references the
	// vector itself and a text reader references its contents.
	struct SceneFileReader {
		SceneFileReader() = default;
		SceneFileReader(const SceneFileReader&) = delete;
		SceneFileReader& operator=(const SceneFileReader&) = delete;
		FUNKE_API Json::IncrementalObjectReader::Result ReadBatch(const std::string& path, std::string& error);

		FUNKE_API Json::IncrementalObjectReader::Result ReadPrefabBatch(uint64_t guid, const std::string& path,
			std::shared_ptr<const Json::Value>& root, std::string& error);

		FileStamp Stamp;
		std::unique_ptr<std::ifstream> Stream;
		std::vector<uint8_t> Bytes;
		std::unique_ptr<Json::IncrementalObjectReader> Reader;
	private:
		Json::IncrementalObjectReader::Result ReadObjectBatch(const std::string& path, std::string& error);
	};
}
