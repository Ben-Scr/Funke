#pragma once

#include <cstdint>

namespace Funke {
	// Nested reads share the first recovery scan on this thread. A new batch or an
	// explicit registry change must still discover files written ahead of the watcher.
	struct AssetRecoveryScan {
		uint64_t Version = 0;
		uint64_t Epoch = 0;
	};

	struct AssetReadBatch {
		unsigned Depth = 0;
		AssetRecoveryScan Scan;

		void Begin() { ++Depth; }
		void End() {
			if (--Depth == 0) Scan = {};
		}
	};

	inline thread_local AssetReadBatch g_AssetReadBatch;

	// Only the scan belongs to the staged scene. Release the thread and the
	// prefab memo between slices, so intervening reads have their own scope.
	class AssetRecoverySlice {
	public:
		explicit AssetRecoverySlice(AssetRecoveryScan& progress) : m_Progress(progress) {
			if (g_AssetReadBatch.Depth == 0) g_AssetReadBatch.Scan = progress;
			g_AssetReadBatch.Begin();
		}
		~AssetRecoverySlice() {
			if (g_AssetReadBatch.Depth == 1) m_Progress = g_AssetReadBatch.Scan;
			g_AssetReadBatch.End();
		}
		AssetRecoverySlice(const AssetRecoverySlice&) = delete;
		AssetRecoverySlice& operator=(const AssetRecoverySlice&) = delete;
	private:
		AssetRecoveryScan& m_Progress;
	};
}
