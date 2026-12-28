#pragma once

#include "Serialization/Json.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Funke::Json {
	// The input must outlive the reader. A batch can end inside a nested
	// container. Root exposes only complete members.
	struct IncrementalObjectReader {
		enum class Result { Pending, Complete, Failed };
		virtual ~IncrementalObjectReader() = default;
		virtual Result ReadBatch(std::string& error) = 0;
		Value Root;
		// During cancellation, the partial array may be larger than the root.
		Value& PendingMember() { return m_Child; }
	protected:
		Value m_Child;
		static constexpr size_t BatchSize = 32;
		static constexpr size_t NodeBatchSize = 2048;
	};

	std::unique_ptr<IncrementalObjectReader> ReadObjectIncrementally(std::string_view text);
}

namespace Funke::SceneSerializerStorage {
	FUNKE_API std::unique_ptr<Json::IncrementalObjectReader> ReadObjectIncrementally(const std::vector<uint8_t>& bytes);
}
