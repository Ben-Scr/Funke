#include "pch.hpp"
#include "Core/FileDrop.hpp"

#include <deque>

namespace Funke::FileDrop {
	namespace {
		constexpr size_t k_Kept = 16;
		struct Entry {
			Drop Data;
			bool Claimed = false;
		};
		struct State {
			bool Hovering = false;
			float X = -1, Y = -1;
			uint64_t Serial = 0;
			std::deque<Entry> Drops;
		};
		State& Get() {
			static State s_State;
			return s_State;
		}
		Entry* FindEntry(uint64_t serial) {
			for (auto& entry : Get().Drops) if (entry.Data.Serial == serial) return &entry;
			return nullptr;
		}
	}

	void OnHover(float x, float y, bool insideGame) {
		auto& state = Get();
		state.Hovering = true;
		state.X = insideGame ? x : -1;
		state.Y = insideGame ? y : -1;
	}

	void OnLeave() {
		auto& state = Get();
		state.Hovering = false;
		state.X = state.Y = -1;
	}

	void OnDrop(float x, float y, bool insideGame, std::vector<std::string> paths) {
		auto& state = Get();
		state.Hovering = false;
		state.X = state.Y = -1;
		if (paths.empty()) return;
		Entry entry;
		entry.Data = { ++state.Serial, x, y, std::move(paths), insideGame };
		state.Drops.push_back(std::move(entry));
		while (state.Drops.size() > k_Kept) state.Drops.pop_front();
	}

	bool GetHover(float& x, float& y) {
		const auto& state = Get();
		x = state.X;
		y = state.Y;
		return state.Hovering;
	}

	uint64_t GetLatestSerial() { return Get().Serial; }

	const Drop* Find(uint64_t serial) {
		const Entry* entry = FindEntry(serial);
		return entry ? &entry->Data : nullptr;
	}

	bool Claim(uint64_t serial) {
		Entry* entry = FindEntry(serial);
		if (!entry || entry->Claimed) return false;
		entry->Claimed = true;
		return true;
	}

	bool IsClaimed(uint64_t serial) {
		const Entry* entry = FindEntry(serial);
		return entry && entry->Claimed;
	}

	void Reset() { Get() = {}; }
}
