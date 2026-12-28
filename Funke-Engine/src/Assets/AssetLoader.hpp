#pragma once

#include "Assets/AssetKind.hpp"
#include "Core/Export.hpp"

#include <cstdint>
#include <cstddef>
#include <string>

namespace Funke {

	enum class AssetLoadStatus {
		NotFound = 0,
		Pending,
		Success,
		Failed,
		Cancelled,
		Unsupported
	};

	struct AssetLoadResult {
		AssetLoadStatus Status = AssetLoadStatus::NotFound;
		uint64_t AssetId = 0;
		std::string Message;
		bool Succeeded() const { return Status == AssetLoadStatus::Success; }
	};

	// Main-thread API; workers own CPU data, Pump publishes into the normal asset caches.
	class FUNKE_API AssetLoader {
	public:
		static void Initialize();
		static void Shutdown();
		static bool IsMainThread();
		// Texture, audio, font (32px) and mesh; 0 means the request was rejected.
		static uint64_t LoadAsync(uint64_t assetId);
		static AssetLoadResult GetResult(uint64_t operationId);
		static bool Cancel(uint64_t operationId);
		// Release every request, including failures; releasing pending work cancels that observer.
		static void Release(uint64_t operationId);
		// Main thread: publication steps until the budget is spent (at least one, at most maxPublications).
		// Textures transfer <=1 MiB (at least one row) per step; allocation/mip generation and other asset
		// types remain indivisible. A negative budget uses the frame budget below.
		static void Pump(double budgetMs = -1.0, size_t maxPublications = SIZE_MAX);
		// Budget Application uses per frame (default 2 ms); raised while a splash or loading screen covers the frame.
		static void SetFrameBudget(double milliseconds);
		static double GetFrameBudget();
		static void Invalidate(AssetKind kind);
		static void RetainAsset(uint64_t assetId);
		static void ReleaseAsset(uint64_t assetId);
		static bool IsAssetRetained(uint64_t assetId);
		static bool HasRetainedAssets();
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
		// If the Web pack cache is over budget, protect current asset requests before
		// the scene manager supplies active and pending scene names.
		static bool BeginWebPackTrim();
#endif

	private:
		AssetLoader() = delete;
	};

}
