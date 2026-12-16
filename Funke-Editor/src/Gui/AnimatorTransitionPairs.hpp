#pragma once

#include "Animation/AnimatorController.hpp"

#include <cstdint>
#include <span>
#include <unordered_set>
#include <vector>

namespace Funke {

	// Parallel arrows depend only on ordered endpoints. Dragging nodes and editing conditions keep them valid.
	class AnimatorTransitionPairs {
	public:
		void Update(std::span<const AnimatorTransition> transitions) {
			if (Matches(transitions)) return;

			std::unordered_set<uint64_t> directed;
			directed.reserve(transitions.size());
			m_Endpoints.resize(transitions.size());
			for (size_t i = 0; i < transitions.size(); ++i) {
				const auto& t = transitions[i];
				m_Endpoints[i] = Key(t.From, t.To);
				directed.insert(m_Endpoints[i]);
			}
			m_Reverse.resize(transitions.size());
			for (size_t i = 0; i < transitions.size(); ++i) {
				const auto& t = transitions[i];
				m_Reverse[i] = directed.contains(Key(t.To, t.From));
			}
		}

		bool HasReverse(size_t i) const { return m_Reverse[i] != 0; }

	private:
		static uint64_t Key(int from, int to) {
			return (uint64_t(uint32_t(from)) << 32) | uint32_t(to);
		}

		bool Matches(std::span<const AnimatorTransition> transitions) const {
			if (m_Endpoints.size() != transitions.size()) return false;
			for (size_t i = 0; i < transitions.size(); ++i) {
				if (m_Endpoints[i] != Key(transitions[i].From, transitions[i].To)) return false;
			}
			return true;
		}

		std::vector<uint64_t> m_Endpoints;
		std::vector<uint8_t> m_Reverse;
	};

}
