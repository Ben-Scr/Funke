#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace Funke {
	class AssetFileHistory {
	public:
		// Shared between the worker that copies files and the editor thread that shows it.
		struct Progress {
			std::atomic<uint64_t> Done{ 0 }, Total{ 0 };
			std::atomic<bool> Cancel{ false };
			float Fraction() const {
				const uint64_t total = Total.load();
				return total ? std::min(1.f, float(double(Done.load()) / double(total))) : 0.f;
			}
		};
		// Oldest steps go once the copies of all steps together exceed the budget.
		static constexpr uint64_t k_DefaultBudget = 4ull << 30;

		struct Change {
			~Change();
			std::string Label;
			std::filesystem::path Storage;
			std::vector<std::filesystem::path> Paths;
			std::vector<std::string> Before;
			std::vector<std::string> After;
			std::function<void(bool)> Validate;
			std::function<void(bool)> Applied;
			bool KeepRecoveryFiles = false;
			// Size of the copies under Storage.
			uint64_t Bytes = 0;
		};
		void Initialize(const std::filesystem::path& assetsRoot);
		std::shared_ptr<Change> Begin(const std::vector<std::string>& paths, std::string label, Progress* progress = nullptr);
		void Commit(const std::shared_ptr<Change>& change);
		// Prepare copies files without touching the undo stacks, so a worker may run it. Publish on the editor thread.
		// Throws, leaving nothing behind, when it is canceled, a file changes meanwhile, or the files exceed the budget.
		std::shared_ptr<Change> PrepareCreated(const std::vector<std::string>& paths, std::string label, Progress* progress = nullptr);
		void Publish(const std::shared_ptr<Change>& change);
		void RecordCreated(const std::vector<std::string>& paths, std::string label);
		bool CanUndo() const { return !m_Undo.empty(); }
		bool CanRedo() const { return !m_Redo.empty(); }
		std::string PeekUndoLabel() const { return CanUndo() ? m_Undo.back()->Label : std::string(); }
		std::string PeekRedoLabel() const { return CanRedo() ? m_Redo.back()->Label : std::string(); }
		std::string Undo();
		std::string Redo();
		void Clear();
		void SetBudget(uint64_t bytes) { m_Budget = bytes; }
		uint64_t GetUsedBytes() const;
		// What the budget cost since the last call, for the status bar; empty when no step was dropped.
		std::string TakeNotice() { return std::exchange(m_Notice, {}); }
		// Move one file without replacing an existing destination or moving a .meta sidecar.
		static void RenameExclusive(const std::filesystem::path& from, const std::filesystem::path& to);
		static bool MoveAsset(const std::filesystem::path& from, const std::filesystem::path& to);
		static bool DestinationAvailable(const std::filesystem::path& path);
	private:
		static std::string Fingerprint(const std::filesystem::path& path) { return Fingerprints({ path }).front(); }
		static std::vector<std::string> Fingerprints(const std::vector<std::filesystem::path>& paths, Progress* progress = nullptr);
		static void Capture(Change& change, bool after, Progress* progress, uint64_t limit = UINT64_MAX);
		std::shared_ptr<Change> Start(const std::vector<std::string>& paths, std::string label) const;
		static void Apply(Change& change, bool redo);
		std::filesystem::path m_Storage;
		std::vector<std::shared_ptr<Change>> m_Undo;
		std::vector<std::shared_ptr<Change>> m_Redo;
		uint64_t m_Budget = k_DefaultBudget;
		std::string m_Notice;
	};
}
