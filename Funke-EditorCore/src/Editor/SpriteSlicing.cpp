#include "pch.hpp"
#include "Editor/SpriteSlicing.hpp"

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <queue>
#include <unordered_map>
#include <utility>

namespace Funke::SpriteSlicing {

	namespace {
		class SliceNames {
		public:
			explicit SliceNames(const std::vector<SpriteSlice>& slices) {
				m_Next.reserve(slices.size());
				for (const auto& slice : slices) m_Next.try_emplace(slice.Name, 2);
			}

			std::string Claim(std::string base) {
				if (base.empty()) base = "slice";
				auto [it, inserted] = m_Next.try_emplace(base, 2);
				if (inserted) return base;
				// References to elements survive rehash when a candidate is inserted.
				auto& next = it->second;
				for (;;) {
					auto candidate = base + "_" + std::to_string(next++);
					if (m_Next.try_emplace(candidate, 2).second) return candidate;
				}
			}
		private:
			std::unordered_map<std::string, size_t> m_Next;
		};

		void Append(std::vector<SpriteSlice>& slices, SliceNames& names, std::string_view stem, int index,
			int x, int y, int w, int h)
		{
			SpriteSlice slice;
			slice.X = x;
			slice.Y = y;
			slice.W = w;
			slice.H = h;
			slice.Name = names.Claim(std::string(stem.empty() ? "slice" : stem) + "_" + std::to_string(index));
			slices.push_back(std::move(slice));
		}
	}

	std::string MakeUniqueName(const std::vector<SpriteSlice>& slices, std::string baseName) {
		if (baseName.empty()) baseName = "slice";
		if (std::none_of(slices.begin(), slices.end(), [&](const SpriteSlice& s) { return s.Name == baseName; })) {
			return baseName;
		}
		return SliceNames(slices).Claim(std::move(baseName));
	}

	void Selection::Clear() {
		m_Order.clear();
		m_Selected.clear();
	}

	void Selection::Toggle(int index) {
		if (index < 0) return;
		if (Contains(index)) {
			m_Selected[index] = 0;
			std::erase(m_Order, index);
		}
		else {
			if (static_cast<size_t>(index) >= m_Selected.size()) m_Selected.resize(static_cast<size_t>(index) + 1);
			m_Selected[index] = 1;
			m_Order.push_back(index);
		}
	}

	void Selection::SelectAll(size_t count) {
		m_Selected.assign(count, 1);
		m_Order.resize(count);
		std::iota(m_Order.begin(), m_Order.end(), 0);
	}

	void Selection::DeleteFrom(std::vector<SpriteSlice>& slices) {
		size_t kept = 0;
		for (size_t i = 0; i < slices.size(); ++i) {
			if (Contains(static_cast<int>(i))) continue;
			if (kept != i) slices[kept] = std::move(slices[i]);
			++kept;
		}
		slices.resize(kept);
		Clear();
	}

	void Selection::Duplicate(std::vector<SpriteSlice>& slices, int textureWidth, int textureHeight) {
		if (Empty()) return;
		SliceNames names(slices);
		const size_t first = slices.size();
		slices.reserve(first + m_Order.size());
		for (int index : m_Order) {
			if (static_cast<size_t>(index) >= first) continue;
			SpriteSlice copy = slices[index];
			copy.X = std::clamp(copy.X + 1, 0, std::max(0, textureWidth - copy.W));
			copy.Y = std::clamp(copy.Y + 1, 0, std::max(0, textureHeight - copy.H));
			copy.Name = names.Claim(std::move(copy.Name));
			slices.push_back(std::move(copy));
		}
		Clear();
		for (size_t i = first; i < slices.size(); ++i) Toggle(static_cast<int>(i));
	}

	int ByGridSize(std::vector<SpriteSlice>& slices, std::string_view stem, int textureWidth, int textureHeight,
		int cellW, int cellH, int padX, int padY, int offsetX, int offsetY)
	{
		if (cellW < 1 || cellH < 1 || padX < 0 || padY < 0 || offsetX < 0 || offsetY < 0) return 0;
		const std::int64_t stepX = std::int64_t(cellW) + padX;
		const std::int64_t stepY = std::int64_t(cellH) + padY;
		if (std::int64_t(offsetX) + cellW > textureWidth || std::int64_t(offsetY) + cellH > textureHeight) return 0;
		SliceNames names(slices);
		int emitted = 0;
		for (std::int64_t y = offsetY; y + cellH <= textureHeight; y += stepY) {
			for (std::int64_t x = offsetX; x + cellW <= textureWidth; x += stepX) {
				Append(slices, names, stem, emitted++, static_cast<int>(x), static_cast<int>(y), cellW, cellH);
			}
		}
		return emitted;
	}

	int ByGridCount(std::vector<SpriteSlice>& slices, std::string_view stem, int textureWidth, int textureHeight,
		int columns, int rows, int padX, int padY)
	{
		if (columns < 1 || rows < 1 || padX < 0 || padY < 0) return -1;
		const auto cellW = (textureWidth - std::int64_t(columns - 1) * padX) / columns;
		const auto cellH = (textureHeight - std::int64_t(rows - 1) * padY) / rows;
		if (cellW < 1 || cellH < 1) return -1;
		// Exclude the remainder so it cannot turn into extra rows or columns of small cells.
		const int width = static_cast<int>(columns * cellW + std::int64_t(columns - 1) * padX);
		const int height = static_cast<int>(rows * cellH + std::int64_t(rows - 1) * padY);
		return ByGridSize(slices, stem, width, height, static_cast<int>(cellW), static_cast<int>(cellH), padX, padY, 0, 0);
	}

	int ByAlpha(std::vector<SpriteSlice>& slices, std::string_view stem, const std::uint8_t* rgba,
		int textureWidth, int textureHeight, std::uint8_t alphaThreshold, int minSize)
	{
		if (!rgba || textureWidth <= 0 || textureHeight <= 0) return 0;
		const int w = textureWidth;
		const int h = textureHeight;
		std::vector<std::uint8_t> visited(static_cast<std::size_t>(w) * h, 0);
		const auto alphaAt = [&](int x, int y) { return rgba[(static_cast<std::size_t>(y) * w + x) * 4 + 3]; };

		SliceNames names(slices);
		int emitted = 0;
		std::queue<std::pair<int, int>> frontier;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				std::uint8_t& seen = visited[static_cast<std::size_t>(y) * w + x];
				if (seen) continue;
				seen = 1;
				if (alphaAt(x, y) < alphaThreshold) continue;

				int minX = x, minY = y, maxX = x, maxY = y;
				frontier.emplace(x, y);
				while (!frontier.empty()) {
					const auto [cx, cy] = frontier.front();
					frontier.pop();
					minX = std::min(minX, cx); maxX = std::max(maxX, cx);
					minY = std::min(minY, cy); maxY = std::max(maxY, cy);
					constexpr int k_Dx[4] = { -1, 1, 0, 0 };
					constexpr int k_Dy[4] = { 0, 0, -1, 1 };
					for (int k = 0; k < 4; ++k) {
						const int nx = cx + k_Dx[k];
						const int ny = cy + k_Dy[k];
						if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
						std::uint8_t& neighbourSeen = visited[static_cast<std::size_t>(ny) * w + nx];
						if (neighbourSeen) continue;
						neighbourSeen = 1;
						if (alphaAt(nx, ny) >= alphaThreshold) frontier.emplace(nx, ny);
					}
				}

				const int sliceW = maxX - minX + 1;
				const int sliceH = maxY - minY + 1;
				if (sliceW < minSize || sliceH < minSize) continue;
				Append(slices, names, stem, emitted++, minX, minY, sliceW, sliceH);
			}
		}
		return emitted;
	}

} // namespace Funke::SpriteSlicing
