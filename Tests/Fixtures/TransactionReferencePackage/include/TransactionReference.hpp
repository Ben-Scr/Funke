#pragma once
#include <cstdint>
#include <map>
#include <string>

namespace Funke::TransactionReference {
	// Opts into editor transactions. ChannelHandle is runtime state: it is not serialized and is
	// reacquired from Channel after a restore.
	struct BeaconComponent {
		float Strength = 1.0f;
		std::string Channel = "alpha";
		uint32_t ChannelHandle = 0;
	};

	// Same data without a restore contract; editor transactions must refuse it.
	struct UncontractedBeaconComponent {
		float Strength = 1.0f;
	};

	// Package-owned external resources a beacon binds to by name. Removing one invalidates its handle.
	class Channels {
	public:
		static uint32_t Create(const std::string& name) {
			auto& table = Table();
			const auto found = table.find(name);
			return found != table.end() ? found->second : table.emplace(name, ++NextHandle()).first->second;
		}
		static bool Remove(const std::string& name) { return Table().erase(name) != 0; }
		static bool Exists(const std::string& name) { return Table().contains(name); }
		static uint32_t Acquire(const std::string& name) {
			const auto found = Table().find(name);
			return found != Table().end() ? found->second : 0;
		}
		static std::string NameOf(uint32_t handle) {
			for (const auto& [name, value] : Table()) if (value == handle && handle != 0) return name;
			return {};
		}
		static void Reset() { Table().clear(); }

	private:
		static std::map<std::string, uint32_t>& Table() { static std::map<std::string, uint32_t> table; return table; }
		static uint32_t& NextHandle() { static uint32_t next = 0; return next; }
	};

	// Knobs for the tests that drive this fixture.
	struct Testing {
		static inline uint32_t ContractVersion = 1; // read by the next FunkePackage_OnLoad
		static inline int FailRestores = 0;         // deserialize throws while positive
		static inline int Restored = 0;             // OnRestored calls
	};
}
