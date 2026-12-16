#pragma once

#include "Animation/AnimationClip.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	// Drag origins follow selection order. Drawing and box selection query membership for every key.
	class AnimationKeySelection {
	public:
		struct KeyRef {
			int Track = -1;
			int Key = -1;
			bool operator==(const KeyRef&) const = default;
		};

		const std::vector<KeyRef>& Items() const { return m_Keys; }
		bool Contains(KeyRef ref) const { return m_Membership.contains(Id(ref)); }

		void Add(KeyRef ref) {
			if (m_Membership.insert(Id(ref)).second) m_Keys.push_back(ref);
		}

		void Clear() {
			m_Keys.clear();
			m_Membership.clear();
		}

		void Select(KeyRef ref, bool additive) {
			if (additive) {
				if (m_Membership.erase(Id(ref))) std::erase(m_Keys, ref);
				else Add(ref);
			}
			else if (!Contains(ref)) {
				Clear();
				Add(ref);
			}
		}

		void SortAndRemap(AnimationClip& clip) {
			AnimationKeySelection remapped;
			ForEachTrack(clip, [&](int track, auto& keys, bool discrete) {
				std::vector<size_t> order(keys.size());
				std::iota(order.begin(), order.end(), size_t{ 0 });
				std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return keys[a].Time < keys[b].Time; });

				std::decay_t<decltype(keys)> sorted;
				sorted.reserve(keys.size());
				bool merged = false;
				for (size_t index : order) {
					// Keep the last numeric key in each run of collisions, dropping that track's selection.
					if (!discrete && !sorted.empty() && std::abs(sorted.back().Time - keys[index].Time) <= 0.0005f) {
						sorted.pop_back();
						merged = true;
					}
					sorted.push_back(std::move(keys[index]));
				}
				keys = std::move(sorted);
				if (!merged) {
					for (size_t i = 0; i < order.size(); ++i) {
						if (Contains({ track, static_cast<int>(order[i]) })) remapped.Add({ track, static_cast<int>(i) });
					}
				}
			});
			*this = std::move(remapped);
		}

		void DeleteFrom(AnimationClip& clip) {
			ForEachTrack(clip, [&](int track, auto& keys, bool) {
				size_t kept = 0;
				for (size_t i = 0; i < keys.size(); ++i) {
					if (Contains({ track, static_cast<int>(i) })) continue;
					if (kept != i) keys[kept] = std::move(keys[i]);
					++kept;
				}
				keys.resize(kept);
			});
			Clear();
		}

	private:
		static uint64_t Id(KeyRef ref) {
			return (static_cast<uint64_t>(static_cast<uint32_t>(ref.Track)) << 32) | static_cast<uint32_t>(ref.Key);
		}

		template<class F>
		void ForEachTrack(AnimationClip& clip, F&& visit) const {
			std::vector<bool> visited(clip.Tracks.size());
			for (KeyRef ref : m_Keys) {
				const size_t index = static_cast<size_t>(ref.Track);
				if (index >= clip.Tracks.size() || visited[index]) continue;
				visited[index] = true;
				AnimationTrack& track = clip.Tracks[index];
				if (track.IsDiscrete()) visit(ref.Track, track.DiscreteKeys, true);
				else visit(ref.Track, track.Curve.Keys, false);
			}
		}

		std::vector<KeyRef> m_Keys;
		std::unordered_set<uint64_t> m_Membership;
	};
}
