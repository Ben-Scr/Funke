#include "pch.hpp"
#include "Profiling/Profiler.hpp"
#include "Assets/AssetLoader.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Core/PlatformDetection.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/FileStamp.hpp"
#if FUNKE_WITH_AUDIO
#include "Audio/Audio.hpp"
#include "Audio/AudioManager.hpp"
#endif
#if FUNKE_WITH_RENDER
#if !FNK_PLATFORM_HAS_THREADS
#include "Assets/AssetBundle.hpp"
#include "Graphics/PngDecoder.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include <fstream>
#endif
#include "Graphics/TextureManager.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Text/FontManager.hpp"
#if FUNKE_WITH_3D
#include "Graphics/MeshAsset.hpp"
#endif
#endif

#include <chrono>
#include <future>
#include <algorithm>
#include <memory>
#include <thread>
#include <unordered_map>
#include <vector>
#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#endif

namespace Funke {

	namespace {
		// Concurrent worker decodes. Two serialized PNG/mesh decoding behind a one-step-per-frame pump.
		size_t MaxPreparations() {
#if defined(__EMSCRIPTEN__)
			constexpr size_t k_Max = 4; // shares the page's fixed pool of Web Workers
#else
			constexpr size_t k_Max = 8;
#endif
			static const size_t s_Count = std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 2, k_Max);
			return s_Count;
		}
		double g_FrameBudgetMs = 2.0;
		constexpr size_t k_MaxRequests = 256;
#if FUNKE_WITH_RENDER && !FNK_PLATFORM_HAS_THREADS
		constexpr size_t k_TextureReadChunk = 256 * 1024;
#endif

		struct PreparedAsset {
			bool Ready = false;
			std::string Error;
#if FUNKE_WITH_AUDIO
			std::unique_ptr<Audio> Sound;
#endif
#if FUNKE_WITH_RENDER
			std::unique_ptr<ImageData> Image;
#if !FNK_PLATFORM_HAS_THREADS
			std::unique_ptr<std::ifstream> TextureFile;
			std::vector<uint8_t> TextureBytes;
			std::unique_ptr<PngDecodeJob> Png;
#endif
			std::shared_ptr<const FontPreparedData> FontData;
#if FUNKE_WITH_3D
			std::unique_ptr<MeshAsset> Mesh;
#endif
#endif
		};

		struct Work {
			uint64_t AssetId = 0;
			AssetKind Kind = AssetKind::Unknown;
			std::string Path;
			std::string ProjectRoot;
			FileStamp SourceStamp;
			FileStamp TextureMetaStamp;
			uint64_t RegistryVersion = 0;
			bool Discarded = false;
			size_t Observers = 0;
#if FUNKE_WITH_RENDER
			Filter FilterMode = Filter::Point;
			Wrap WrapU = Wrap::Clamp;
			Wrap WrapV = Wrap::Clamp;
			float FontSize = 32.0f;
#endif
			std::future<PreparedAsset> Future;
			std::unique_ptr<PreparedAsset> Prepared;
#if FUNKE_WITH_RENDER
			std::unique_ptr<Texture2D> Upload;
			int UploadedRows = 0;
			bool MipsFinished = false;
#endif
		};

		struct Request {
			AssetLoadResult Result;
			std::shared_ptr<Work> Preparation;
		};

		bool g_Initialized = false;
		std::thread::id g_MainThread;
		uint64_t g_NextId = 1;
		std::unordered_map<uint64_t, Request> g_Requests;
		std::vector<std::shared_ptr<Work>> g_Work;
		std::unordered_map<uint64_t, size_t> g_RetainedAssets;

		bool Supports(AssetKind kind) {
			switch (kind) {
#if FUNKE_WITH_AUDIO
			case AssetKind::Audio: return true;
#endif
#if FUNKE_WITH_RENDER
			case AssetKind::Texture:
			case AssetKind::Font: return true;
#if FUNKE_WITH_3D
			case AssetKind::Mesh: return true;
#endif
#endif
			default: return false;
			}
		}

		bool IsCached(const Work& work) {
			switch (work.Kind) {
#if FUNKE_WITH_AUDIO
			case AssetKind::Audio:
				return AudioManager::FindLoadedAudio(work.Path).IsValid();
#endif
#if FUNKE_WITH_RENDER
			case AssetKind::Texture:
				return TextureManager::IsValid(TextureManager::GetTextureHandle(work.Path, work.FilterMode, work.WrapU, work.WrapV));
			case AssetKind::Font:
				return FontManager::FindLoadedFontByUUID(work.AssetId, work.FontSize).IsValid();
#if FUNKE_WITH_3D
			case AssetKind::Mesh: return MeshLibrary::FindLoaded(work.AssetId) != nullptr;
#endif
#endif
			default: return false;
			}
		}

		PreparedAsset Prepare(const Work& work) {
			LoadingScope timing("Assets.Decode");
			PreparedAsset prepared;
			try {
				switch (work.Kind) {
#if FUNKE_WITH_AUDIO
				case AssetKind::Audio:
					prepared.Sound = std::make_unique<Audio>();
					prepared.Ready = prepared.Sound->LoadFromFile(work.Path);
					break;
#endif
#if FUNKE_WITH_RENDER
				case AssetKind::Texture:
#if FNK_PLATFORM_HAS_THREADS
					prepared.Image = Texture2D::DecodeFileToCpu(work.Path.c_str(), false);
					prepared.Ready = prepared.Image != nullptr;
#else
					if (work.SourceStamp.Size > k_TextureReadChunk && !AssetBundle::ContainsMounted(Path::FromUtf8(work.Path))) {
						if (work.SourceStamp.Size > static_cast<uintmax_t>(INT32_MAX)) break;
						prepared.TextureFile = std::make_unique<std::ifstream>(Path::FromUtf8(work.Path), std::ios::binary);
						if (!*prepared.TextureFile) break;
						prepared.TextureBytes.reserve(static_cast<size_t>(work.SourceStamp.Size));
						prepared.Ready = true;
						break;
					}
					prepared.TextureBytes = File::ReadAllBytes(work.Path);
					prepared.Image = DecodeTextureStep(prepared.TextureBytes, prepared.Png);
					prepared.Ready = prepared.Image || prepared.Png;
					if (!prepared.Png) prepared.TextureBytes = std::vector<uint8_t>{};
#endif
					break;
				case AssetKind::Font:
					prepared.FontData = Font::PrepareFromFile(work.Path, work.FontSize);
					prepared.Ready = prepared.FontData != nullptr;
					break;
#if FUNKE_WITH_3D
				case AssetKind::Mesh:
					prepared.Mesh = std::make_unique<MeshAsset>();
					prepared.Ready = MeshLibrary::LoadAssetFromFile(work.Path, *prepared.Mesh);
					break;
#endif
#endif
				default: break;
				}
				if (!prepared.Ready) prepared.Error = "Could not read or decode asset: " + work.Path;
			}
			catch (const std::exception& error) { prepared.Error = error.what(); }
			catch (...) { prepared.Error = "Asset preparation failed"; }
			return prepared;
		}

		bool Publish(const Work& work, PreparedAsset& prepared) {
			LoadingScope timing("Assets.Publish");
			if (IsCached(work)) return true;
			switch (work.Kind) {
#if FUNKE_WITH_AUDIO
			case AssetKind::Audio:
				return AudioManager::LoadDecodedAudio(std::move(prepared.Sound)).IsValid();
#endif
#if FUNKE_WITH_RENDER
			case AssetKind::Texture:
				return prepared.Image && TextureManager::IsValid(TextureManager::LoadTextureFromImage(
					work.Path, *prepared.Image, work.FilterMode, work.WrapU, work.WrapV));
			case AssetKind::Font:
				return FontManager::LoadPreparedFont(work.AssetId, prepared.FontData).IsValid();
#if FUNKE_WITH_3D
			case AssetKind::Mesh:
				return prepared.Mesh && MeshLibrary::StoreLoadedAsset(work.AssetId, work.Path, std::move(*prepared.Mesh));
#endif
#endif
			default: return false;
			}
		}

#if FUNKE_WITH_RENDER
		// Upper bound on GPU execution: from the transfer call until the queue reports everything submitted so far
		// as done, observed at the next event poll (end of frame). Includes earlier queued frame work.
		void TrackGpuCompletion(const char* phase, uint64_t units) {
			if (!LoadingDiagnostics::IsEnabled() || !WebGPUBackend::IsInitialized()) return;
			const wgpu::Queue queue = WebGPUBackend::GetQueue();
			if (!queue) return;
			const auto start = std::chrono::steady_clock::now();
			queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowProcessEvents,
				[phase, units, start](wgpu::QueueWorkDoneStatus status, wgpu::StringView) {
					if (status != wgpu::QueueWorkDoneStatus::Success) return;
					LoadingDiagnostics::Record(phase,
						std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), -1, units);
				});
		}
#endif

		enum class Publication { Pending, Success, Failed };
		Publication PublishStep(Work& work, double budget) {
			if (IsCached(work)) return Publication::Success;
			auto& prepared = *work.Prepared;
			if (!prepared.Ready) return Publication::Failed;
#if FUNKE_WITH_RENDER
			if (work.Kind == AssetKind::Texture) {
#if !FNK_PLATFORM_HAS_THREADS
				if (prepared.TextureFile) {
					const size_t offset = prepared.TextureBytes.size();
					const size_t size = static_cast<size_t>(work.SourceStamp.Size);
					const size_t count = std::min(k_TextureReadChunk, size - offset);
					LoadingScope timing("Assets.TextureRead", budget, count);
					prepared.TextureBytes.resize(offset + count);
					if (!prepared.TextureFile->read(reinterpret_cast<char*>(prepared.TextureBytes.data() + offset), count)) {
						prepared.Error = "Could not read texture: " + work.Path;
						return Publication::Failed;
					}
					if (offset + count == size) prepared.TextureFile.reset();
					return Publication::Pending;
				}
				if (!prepared.TextureBytes.empty()) {
					LoadingScope timing("Assets.PngStep", budget);
					prepared.Image = DecodeTextureStep(prepared.TextureBytes, prepared.Png);
					if (prepared.Png) return Publication::Pending;
					prepared.TextureBytes = std::vector<uint8_t>{};
					if (prepared.Image) return Publication::Pending;
					prepared.Error = "Could not decode texture: " + work.Path;
					return Publication::Failed;
				}
#endif
				if (!prepared.Image) return Publication::Failed;
				// Dawn turns every upload on a lost device into a silent no-op; never publish what it left behind.
				if (WebGPUBackend::IsDeviceLost()) {
					prepared.Error = "GPU device was lost during the texture upload";
					return Publication::Failed;
				}
				const auto& image = *prepared.Image;
				if (!work.Upload) {
					LoadingScope timing("Assets.TextureAllocate", budget);
					work.Upload = std::make_unique<Texture2D>();
					return work.Upload->CreateForUpload(image.Width, image.Height,
						work.FilterMode, work.WrapU, work.WrapV, true) ? Publication::Pending : Publication::Failed;
				}
				if (work.UploadedRows < image.Height) {
					constexpr size_t k_ChunkBytes = 1024 * 1024;
					const size_t stride = static_cast<size_t>(image.Width) * 4u;
					const int rows = std::min(image.Height - work.UploadedRows,
						static_cast<int>(std::max<size_t>(1, k_ChunkBytes / stride)));
					LoadingScope timing("Assets.TextureTransfer", budget, stride * rows);
					if (!work.Upload->UploadRows(work.UploadedRows, rows,
						image.Pixels + stride * work.UploadedRows, stride * rows)) return Publication::Failed;
					TrackGpuCompletion("Assets.TextureTransferGpuDone", stride * rows);
					work.UploadedRows += rows;
					return Publication::Pending;
				}
				if (!work.MipsFinished) {
					LoadingScope timing("Assets.TextureMips", budget);
					work.MipsFinished = work.Upload->FinishUpload();
					if (work.MipsFinished) TrackGpuCompletion("Assets.TextureMipsGpuDone", 1);
					return work.MipsFinished ? Publication::Pending : Publication::Failed;
				}
				LoadingScope timing("Assets.Publish", budget);
				return TextureManager::IsValid(TextureManager::PublishUploadedTexture(work.Path, std::move(*work.Upload)))
					? Publication::Success : Publication::Failed;
			}
#endif
			return Publish(work, prepared) ? Publication::Success : Publication::Failed;
		}

		bool HasObservers(const std::shared_ptr<Work>& work) {
			return work->Observers != 0;
		}

		void ReleasePreparation(Request& request) {
			if (!request.Preparation) return;
			--request.Preparation->Observers;
			request.Preparation.reset();
		}

		void Complete(const std::shared_ptr<Work>& work, AssetLoadStatus status, const std::string& message = {}) {
			FUNKE_PROFILE_SCOPE("Assets.Complete");
			for (auto& [id, request] : g_Requests) {
				if (request.Preparation != work) continue;
				if (request.Result.Status == AssetLoadStatus::Pending) {
					request.Result.Status = status;
					request.Result.Message = message;
				}
				ReleasePreparation(request);
			}
		}

		bool Revalidate(const std::shared_ptr<Work>& work, const PreparedAsset* prepared = nullptr) {
			if (work->Discarded) return false;
			const bool registryChanged = work->RegistryVersion != AssetRegistry::GetChangeVersion();
			if (!registryChanged && !prepared) return true;
			const auto* project = ProjectManager::GetCurrentProject();
			bool unchanged = work->ProjectRoot == (project ? project->RootDirectory : std::string{})
				&& (!registryChanged || (AssetRegistry::ResolvePath(work->AssetId) == work->Path
					&& AssetRegistry::GetKind(work->AssetId) == work->Kind))
				&& FileStamp::Read(work->Path) == work->SourceStamp
				&& (work->Kind != AssetKind::Texture
					|| FileStamp::Read(AssetRegistry::GetMetaPath(work->Path)) == work->TextureMetaStamp);
#if FUNKE_WITH_RENDER && FUNKE_WITH_3D
			if (unchanged && prepared && prepared->Mesh) {
				for (const auto& [path, stamp] : prepared->Mesh->SourceDependencies) {
					if (FileStamp::Read(path) != stamp) { unchanged = false; break; }
				}
			}
#endif
			if (unchanged) {
				work->RegistryVersion = AssetRegistry::GetChangeVersion();
				return true;
			}
			work->Discarded = true;
			Complete(work, AssetLoadStatus::Cancelled, "Asset or project changed during loading");
			return false;
		}
	}

	void AssetLoader::Initialize() {
		if (g_Initialized) return;
		g_MainThread = std::this_thread::get_id();
		g_Requests.clear();
		g_RetainedAssets.clear();
		g_Initialized = true;
	}

	bool AssetLoader::IsMainThread() {
		return g_Initialized && std::this_thread::get_id() == g_MainThread;
	}

	uint64_t AssetLoader::LoadAsync(uint64_t assetId) {
		FUNKE_PROFILE_SCOPE("Assets.Request");
		if (!IsMainThread() || assetId == 0 || g_Requests.size() >= k_MaxRequests) return 0;
		const uint64_t id = g_NextId++;
		Request request{ { AssetLoadStatus::Pending, assetId, {} }, {} };
		const AssetKind kind = AssetRegistry::GetKind(assetId);
		const std::string path = AssetRegistry::ResolvePath(assetId);
		if (path.empty()) {
			request.Result.Status = AssetLoadStatus::Failed;
			request.Result.Message = "Asset GUID could not be resolved";
		}
		else if (!Supports(kind)) {
			request.Result.Status = AssetLoadStatus::Unsupported;
			request.Result.Message = "This asset type does not support asynchronous loading";
		}
		else {
			for (const auto& work : g_Work) {
				if (work->AssetId == assetId && Revalidate(work) && work->Path == path) {
					request.Preparation = work;
					break;
				}
			}
			if (!request.Preparation) {
				auto work = std::make_shared<Work>();
				work->AssetId = assetId;
				work->Kind = kind;
				work->Path = path;
				if (const auto* project = ProjectManager::GetCurrentProject()) work->ProjectRoot = project->RootDirectory;
				work->SourceStamp = FileStamp::Read(path);
				if (kind == AssetKind::Texture) work->TextureMetaStamp = FileStamp::Read(AssetRegistry::GetMetaPath(path));
				work->RegistryVersion = AssetRegistry::GetChangeVersion();
#if FUNKE_WITH_RENDER
				if (kind == AssetKind::Texture) {
					const TextureMeta meta = AssetRegistry::ReadTextureMeta(path);
					if (meta.HasImportBlock) {
						work->FilterMode = meta.Import.FilterMode == Filter::Default ? Filter::Point : meta.Import.FilterMode;
						work->WrapU = meta.Import.WrapU;
						work->WrapV = meta.Import.WrapV;
					}
				}
				if (kind == AssetKind::Font) work->FontSize = static_cast<float>(FontManager::QuantizeBakeSize(32.0f));
#endif
				g_Work.push_back(work);
				request.Preparation = std::move(work);
			}
		}
		auto& stored = g_Requests.emplace(id, std::move(request)).first->second;
		if (stored.Preparation) ++stored.Preparation->Observers;
		return id;
	}

	AssetLoadResult AssetLoader::GetResult(uint64_t operationId) {
		if (std::this_thread::get_id() != g_MainThread) return {};
		const auto found = g_Requests.find(operationId);
		return found == g_Requests.end() ? AssetLoadResult{} : found->second.Result;
	}

	bool AssetLoader::Cancel(uint64_t operationId) {
		if (!IsMainThread()) return false;
		auto found = g_Requests.find(operationId);
		if (found == g_Requests.end() || found->second.Result.Status != AssetLoadStatus::Pending) return false;
		found->second.Result.Status = AssetLoadStatus::Cancelled;
		ReleasePreparation(found->second);
		return true;
	}

	void AssetLoader::Release(uint64_t operationId) {
		if (std::this_thread::get_id() != g_MainThread) return;
		const auto found = g_Requests.find(operationId);
		if (found == g_Requests.end()) return;
		ReleasePreparation(found->second);
		g_Requests.erase(found);
	}

	void AssetLoader::Invalidate(AssetKind kind) {
		if (!IsMainThread()) return;
		for (const auto& work : g_Work) {
			if (work->Kind != kind) continue;
			work->Discarded = true;
			Complete(work, AssetLoadStatus::Cancelled, "Asset cache was invalidated");
		}
	}

	void AssetLoader::RetainAsset(uint64_t assetId) {
		if (IsMainThread() && assetId != 0) ++g_RetainedAssets[assetId];
	}

	void AssetLoader::ReleaseAsset(uint64_t assetId) {
		if (std::this_thread::get_id() != g_MainThread) return;
		const auto it = g_RetainedAssets.find(assetId);
		if (it != g_RetainedAssets.end() && --it->second == 0) g_RetainedAssets.erase(it);
	}

	bool AssetLoader::IsAssetRetained(uint64_t assetId) {
		return std::this_thread::get_id() == g_MainThread && g_RetainedAssets.contains(assetId);
	}

	bool AssetLoader::HasRetainedAssets() {
		return std::this_thread::get_id() == g_MainThread && !g_RetainedAssets.empty();
	}

#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
	bool AssetLoader::BeginWebPackTrim() {
		if (!EM_ASM_INT({
			return Module['funkeBeginPackTrim'] && Module['funkeBeginPackTrim']() ? 1 : 0;
		})) return false;
		const auto keep = [](uint64_t id) {
			EM_ASM({ Module['funkeKeepAsset'](UTF8ToString($0)); }, std::to_string(id).c_str());
		};
		for (const auto& work : g_Work) keep(work->AssetId);
		for (const auto& entry : g_RetainedAssets) keep(entry.first);
		return true;
	}
#endif

	void AssetLoader::SetFrameBudget(double milliseconds) {
		g_FrameBudgetMs = std::max(0.0, milliseconds);
	}

	double AssetLoader::GetFrameBudget() {
		return g_FrameBudgetMs;
	}

	void AssetLoader::Pump(double budgetMs, size_t maxPublications) {
		if (budgetMs < 0.0) budgetMs = g_FrameBudgetMs;
		LoadingScope timing("Assets.Pump", std::max(0.0, budgetMs));
		if (!IsMainThread()) return;
#if FUNKE_WITH_RENDER
		TextureUploadBatch uploadBatch;
#endif
		const auto start = std::chrono::steady_clock::now();
		const auto deadline = start + std::chrono::duration<double, std::milli>(std::max(0.0, budgetMs));
		size_t publications = 0;
#if !FNK_PLATFORM_HAS_THREADS
		int inlineDecodes = 0;
#endif
		for (auto it = g_Work.begin(); it != g_Work.end();) {
			const auto& work = *it;
			Revalidate(work);
#if FNK_PLATFORM_HAS_THREADS
			if (work->Future.valid() && work->Future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
				++it; continue;
			}
#endif
			if (!HasObservers(work)) { it = g_Work.erase(it); continue; }
			if (!work->Future.valid() && !work->Prepared) { ++it; continue; }
			if (publications >= maxPublications || (publications && std::chrono::steady_clock::now() >= deadline)) {
				++it; continue;
			}
#if !FNK_PLATFORM_HAS_THREADS
			// A deferred get() cannot yield. Only start another decode if the remaining
			// budget covers the average cost so far, including publication and release.
			if (!work->Prepared) {
				const auto now = std::chrono::steady_clock::now();
				if (inlineDecodes && now + (now - start) / inlineDecodes >= deadline) { ++it; continue; }
				++inlineDecodes;
			}
#endif
			try {
				if (!work->Prepared) work->Prepared = std::make_unique<PreparedAsset>(work->Future.get());
				if (!Revalidate(work, work->Prepared.get())) { it = g_Work.erase(it); continue; }
				++publications;
				auto result = PublishStep(*work, std::max(0.0, budgetMs));
				// Keep advancing the same asset (e.g. its next 1 MiB row chunk) while the budget lasts.
				while (result == Publication::Pending && publications < maxPublications
					&& std::chrono::steady_clock::now() < deadline) {
					++publications;
					result = PublishStep(*work, std::max(0.0, budgetMs));
				}
				if (result == Publication::Pending) { ++it; continue; }
				const bool loaded = result == Publication::Success;
				Complete(work, loaded ? AssetLoadStatus::Success : AssetLoadStatus::Failed,
					loaded ? "" : (work->Prepared->Error.empty() ? "Asset publication failed" : work->Prepared->Error));
			}
			catch (const std::exception& error) { Complete(work, AssetLoadStatus::Failed, error.what()); }
			catch (...) { Complete(work, AssetLoadStatus::Failed, "Asset publication failed"); }
			LoadingScope release("Assets.Release", std::max(0.0, budgetMs));
			it = g_Work.erase(it);
		}

		size_t active = 0;
		for (const auto& work : g_Work) if (work->Future.valid()) ++active;
		for (auto it = g_Work.begin(); it != g_Work.end();) {
			const auto& work = *it;
			if (work->Future.valid() || work->Prepared) { ++it; continue; }
			try {
				if (IsCached(*work)) {
					Complete(work, AssetLoadStatus::Success);
					it = g_Work.erase(it);
					continue;
				}
#if defined(__EMSCRIPTEN__)
				// Let fetch advance between frames before the decoder opens the file synchronously.
				const int available = EM_ASM_INT({
					return Module['funkeRequestAsset'] ? Module['funkeRequestAsset'](UTF8ToString($0)) : 1;
				}, std::to_string(work->AssetId).c_str());
				if (available == 0) { ++it; continue; }
				if (available < 0) {
					Complete(work, AssetLoadStatus::Failed, "Web asset download failed: " + work->Path);
					it = g_Work.erase(it);
					continue;
				}
#endif
#if FNK_PLATFORM_HAS_THREADS
				if (active >= MaxPreparations()) { ++it; continue; }
				work->Future = std::async(std::launch::async, [preparation = work.get()] { return Prepare(*preparation); });
				++active;
#else
				// Cooperative: get() in a later Pump prepares this asset on the calling thread.
				work->Future = std::async(std::launch::deferred, [preparation = work.get()] { return Prepare(*preparation); });
#endif
			}
			catch (const std::exception& error) {
				Complete(work, AssetLoadStatus::Failed, error.what());
				it = g_Work.erase(it);
				continue;
			}
			++it;
		}
	}

	void AssetLoader::Shutdown() {
		if (!IsMainThread()) return;
		g_Initialized = false;
		for (const auto& work : g_Work) Complete(work, AssetLoadStatus::Cancelled, "Asset loader shut down");
		// Wait while decoders and their libraries are still alive; workers never publish resources.
		for (const auto& work : g_Work) if (work->Future.valid()) work->Future.wait();
		g_Work.clear();
	}

}
