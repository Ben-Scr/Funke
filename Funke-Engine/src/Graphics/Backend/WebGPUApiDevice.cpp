#include "pch.hpp"
#include "Graphics/Backend/WebGPUApiInternal.hpp"
#include "Core/Application.hpp"
#include "Core/Engine.hpp"
#include "Core/Log.hpp"
#include "Graphics/Backend/PipelineDiskCache.hpp"
#include "Graphics/Backend/WebGPUSurfaceSource.hpp"
#include "Graphics/GLInitSpecifications.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Utils/Timer.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <system_error>
#include <thread>
#include <vector>
#if defined(FNK_PLATFORM_WINDOWS)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <Windows.h>
    #include <dawn/native/D3DBackend.h>
    #include <dxgi1_6.h>
#endif

namespace Funke {
	using namespace WebGPUDetail;

	namespace {
		struct StartupTimings {
			float Runtime = 0;
			float Instance = 0;
			float Surface = 0;
			float AdapterSelection = 0;
			float AdapterRequest = 0;
			float AdapterWait = 0;
			float DeviceRequest = 0;
			float DeviceWait = 0;
			float Configure = 0;
			uint32_t AdapterRequests = 0;
			const char* AdapterPath = "standard";
		};

		const char* AdapterTypeName(wgpu::AdapterType t) {
			switch (t) {
				case wgpu::AdapterType::DiscreteGPU:   return "DiscreteGPU";
				case wgpu::AdapterType::IntegratedGPU: return "IntegratedGPU";
				case wgpu::AdapterType::CPU:           return "CPU";
				default:                               return "Unknown";
			}
		}

		const char* BackendTypeName(wgpu::BackendType t) {
			switch (t) {
				case wgpu::BackendType::WebGPU:  return "WebGPU";
				case wgpu::BackendType::D3D11:   return "Direct3D11";
				case wgpu::BackendType::D3D12:   return "Direct3D12";
				case wgpu::BackendType::Vulkan:  return "Vulkan";
				case wgpu::BackendType::Metal:   return "Metal";
				case wgpu::BackendType::OpenGL:  return "OpenGL";
				case wgpu::BackendType::OpenGLES:return "OpenGLES";
				case wgpu::BackendType::Null:    return "Null";
				default:                         return "Unknown";
			}
		}

		GraphicsApi MapGraphicsApi(wgpu::BackendType type) noexcept {
			switch (type) {
				case wgpu::BackendType::WebGPU:  return GraphicsApi::WebGPU;
				case wgpu::BackendType::D3D11:   return GraphicsApi::Direct3D11;
				case wgpu::BackendType::D3D12:   return GraphicsApi::Direct3D12;
				case wgpu::BackendType::Vulkan:  return GraphicsApi::Vulkan;
				case wgpu::BackendType::Metal:   return GraphicsApi::Metal;
				case wgpu::BackendType::OpenGL:  return GraphicsApi::OpenGL;
				case wgpu::BackendType::OpenGLES:return GraphicsApi::OpenGLES;
				default:                         return GraphicsApi::Unknown;
			}
		}

		constexpr char ToAsciiLower(char value) noexcept {
			return value >= 'A' && value <= 'Z'
				? static_cast<char>(value + ('a' - 'A'))
				: value;
		}

		bool ContainsAsciiCaseInsensitive(std::string_view value, std::string_view token) noexcept {
			if (token.empty()) return true;
			if (token.size() > value.size()) return false;

			for (size_t start = 0; start <= value.size() - token.size(); ++start) {
				bool matches = true;
				for (size_t offset = 0; offset < token.size(); ++offset) {
					if (ToAsciiLower(value[start + offset]) != ToAsciiLower(token[offset])) {
						matches = false;
						break;
					}
				}
				if (matches) return true;
			}

			return false;
		}

		GpuVendor MapGpuVendor(
			uint32_t vendorId,
			std::string_view vendorName,
			std::string_view deviceName) noexcept
		{
			switch (vendorId) {
				case 0x10DEu: return GpuVendor::NVIDIA;
				case 0x1002u: return GpuVendor::AMD;
				case 0x8086u: return GpuVendor::Intel;
				case 0x106Bu: return GpuVendor::Apple;
				case 0x13B5u: return GpuVendor::ARM;
				case 0x1414u: return GpuVendor::Microsoft;
				case 0x17CBu:
				case 0x5143u:
				case 0x4D4F4351u: return GpuVendor::Qualcomm;
				default: break;
			}

			auto contains = [vendorName, deviceName](std::string_view token) noexcept {
				return ContainsAsciiCaseInsensitive(vendorName, token)
					|| ContainsAsciiCaseInsensitive(deviceName, token);
			};

			if (contains("NVIDIA")) return GpuVendor::NVIDIA;
			if (contains("Intel")) return GpuVendor::Intel;
			if (contains("AMD") || contains("Advanced Micro Devices") || contains("Radeon")) return GpuVendor::AMD;
			if (vendorName == "ATI" || ContainsAsciiCaseInsensitive(deviceName, "ATI Technologies")) return GpuVendor::AMD;
			if (contains("Apple")) return GpuVendor::Apple;
			if (contains("Qualcomm") || contains("Adreno")) return GpuVendor::Qualcomm;
			if (contains("ARM") || contains("Mali")) return GpuVendor::ARM;
			if (contains("Microsoft") || contains("WARP")) return GpuVendor::Microsoft;
			return GpuVendor::Unknown;
		}

		std::string FromStringView(wgpu::StringView sv) {
			if (sv.data == nullptr || sv.length == 0) return {};
			return std::string(sv.data, sv.length);
		}

		wgpu::BackendType PreferredBackendType() {
			FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project) return wgpu::BackendType::Undefined;
			switch (project->ActiveRenderBackend) {
				case FunkeProject::RenderBackend::Auto:       return wgpu::BackendType::Undefined;
				case FunkeProject::RenderBackend::Vulkan:     return wgpu::BackendType::Vulkan;
				case FunkeProject::RenderBackend::Direct3D11: return wgpu::BackendType::D3D11;
				case FunkeProject::RenderBackend::Direct3D12: return wgpu::BackendType::D3D12;
				case FunkeProject::RenderBackend::OpenGL:     return wgpu::BackendType::OpenGL;
				case FunkeProject::RenderBackend::Metal:      return wgpu::BackendType::Metal;
				case FunkeProject::RenderBackend::OpenGLES:   return wgpu::BackendType::OpenGLES;
			}
			return wgpu::BackendType::Undefined;
		}

		void AppendBackend(std::vector<wgpu::BackendType>& candidates, wgpu::BackendType type) {
			if (type == wgpu::BackendType::Undefined) return;
			if (std::find(candidates.begin(), candidates.end(), type) == candidates.end()) {
				candidates.push_back(type);
			}
		}

		std::vector<wgpu::BackendType> BackendCandidates() {
			if (g_Headless) return { wgpu::BackendType::Null };
			std::vector<wgpu::BackendType> candidates;
			const wgpu::BackendType preferred = PreferredBackendType();
#if defined(FNK_DAWN_NO_VULKAN)
			// Shipped Windows builds link Dawn without Vulkan (premake5.lua ApplyDawnLibDirs).
			if (preferred == wgpu::BackendType::Vulkan) {
				FNK_CORE_WARN_TAG("WebGPUApi", "This build has no Vulkan backend; using Direct3D instead.");
			}
			else
#endif
			AppendBackend(candidates, preferred);

#if defined(FNK_PLATFORM_WINDOWS)
			AppendBackend(candidates, wgpu::BackendType::D3D12);
#if !defined(FNK_DAWN_NO_VULKAN)
			AppendBackend(candidates, wgpu::BackendType::Vulkan);
#endif
			AppendBackend(candidates, wgpu::BackendType::D3D11);
			AppendBackend(candidates, wgpu::BackendType::OpenGL);
#elif defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_IOS)
			AppendBackend(candidates, wgpu::BackendType::Metal);
#elif defined(FNK_PLATFORM_ANDROID)
			AppendBackend(candidates, wgpu::BackendType::Vulkan);
			AppendBackend(candidates, wgpu::BackendType::OpenGLES);
#elif defined(FNK_PLATFORM_WEB)
			AppendBackend(candidates, wgpu::BackendType::WebGPU);
#else
			AppendBackend(candidates, wgpu::BackendType::Vulkan);
			AppendBackend(candidates, wgpu::BackendType::OpenGL);
#endif

			return candidates;
		}

		void PrepareBackendRuntime(wgpu::BackendType type) {
#if defined(FNK_PLATFORM_WINDOWS)
			static bool d3dAttempted = false;
			static bool vulkanAttempted = false;
			static HMODULE d3dCompiler = nullptr;
			static HMODULE vulkan = nullptr;

			if ((type == wgpu::BackendType::D3D11 || type == wgpu::BackendType::D3D12)
				&& !d3dAttempted) {
				d3dAttempted = true;
				d3dCompiler = ::LoadLibraryW(L"d3dcompiler_47.dll");
				FNK_CORE_INFO_TAG("WebGPUApi", "D3D compiler preload: {}",
					d3dCompiler ? "ok" : "missing");
			}

			if (type == wgpu::BackendType::Vulkan && !vulkanAttempted) {
				vulkanAttempted = true;
				vulkan = ::LoadLibraryW(L"vulkan-1.dll");
				FNK_CORE_INFO_TAG("WebGPUApi", "Vulkan loader preload: {}",
					vulkan ? "ok" : "missing");
			}
#else
			(void)type;
#endif
		}

#if defined(FNK_PLATFORM_WINDOWS)
		bool TryGetPreferredAdapterLuid(LUID& luid, bool software = false) {
			FUNKE_PROFILE_SCOPE("WebGPU.SelectPreferredAdapter");
			static const HMODULE dxgi = ::LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
			if (!dxgi) return false;
			using CreateFactory = HRESULT(WINAPI*)(UINT, REFIID, void**);
			const auto createFactory = reinterpret_cast<CreateFactory>(::GetProcAddress(dxgi, "CreateDXGIFactory2"));
			if (!createFactory) return false;
			Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
			if (FAILED(createFactory(0, IID_PPV_ARGS(&factory)))) return false;
			Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
			if (software) {
				if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)))) return false;
			} else if (FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
				IID_PPV_ARGS(&adapter)))) return false;
			DXGI_ADAPTER_DESC1 description{};
			if (FAILED(adapter->GetDesc1(&description))
				|| bool(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != software) return false;
			luid = description.AdapterLuid;
			return true;
		}
#endif

		bool TryRequestAdapter(wgpu::BackendType backendType,
			wgpu::Adapter& outAdapter, std::string& outError, StartupTimings& timings,
			const wgpu::ChainedStruct* adapterOptions = nullptr)
		{
			wgpu::RequestAdapterOptions opts{};
			opts.nextInChain = adapterOptions;
			opts.compatibleSurface = g_Surface;
			opts.powerPreference   = wgpu::PowerPreference::HighPerformance;
			opts.backendType       = backendType;
			const char* testAdapter = g_Headless ? nullptr : std::getenv("FUNKE_TEST_GPU_ADAPTER");

#if defined(FNK_PLATFORM_ANDROID)
			// Mali drivers (seen on G715) cache a subpass for every distinct VkRenderingInfo and never free it;
			// with fresh swapchain views each frame that leaked ~100 MB/s until the process was killed.
			// Classic render passes are cached by Dawn itself. Dawn already does this for Mali-G68.
			const char* const disabledToggles[] = { "vulkan_use_dynamic_rendering" };
			wgpu::DawnTogglesDescriptor toggles{};
			if (backendType == wgpu::BackendType::Vulkan) {
				toggles.nextInChain = opts.nextInChain;
				toggles.disabledToggleCount = 1;
				toggles.disabledToggles = disabledToggles;
				opts.nextInChain = &toggles;
			}
#endif

			struct AdapterCtx { wgpu::Adapter Adapter; std::string Error; };
			AdapterCtx ctx;

			wgpu::Future future{};
			{
				FUNKE_PROFILE_SCOPE("WebGPU.RequestAdapter");
				Timer timer;
				++timings.AdapterRequests;
				future = g_Instance.RequestAdapter(
					&opts,
					wgpu::CallbackMode::WaitAnyOnly,
					[&ctx](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView msg) {
						if (status == wgpu::RequestAdapterStatus::Success) {
							ctx.Adapter = std::move(adapter);
						} else {
							ctx.Error = FromStringView(msg);
						}
					});
				timings.AdapterRequest += timer.ElapsedMilliseconds();
			}

			wgpu::FutureWaitInfo wait{ future };
			{
				FUNKE_PROFILE_SCOPE("WebGPU.WaitAdapter");
				Timer timer;
				g_Instance.WaitAny(1, &wait, /*timeoutNS*/ UINT64_MAX);
				timings.AdapterWait += timer.ElapsedMilliseconds();
			}

			if (!ctx.Adapter) {
				outError = std::move(ctx.Error);
				return false;
			}
			if (testAdapter) {
				wgpu::AdapterInfo info{};
				ctx.Adapter.GetInfo(&info);
				const bool software = info.adapterType == wgpu::AdapterType::CPU;
				const bool hardware = info.adapterType == wgpu::AdapterType::DiscreteGPU
					|| info.adapterType == wgpu::AdapterType::IntegratedGPU;
				if ((std::string_view(testAdapter) == "software" && !software)
					|| (std::string_view(testAdapter) == "hardware" && !hardware)) {
					outError = "Adapter does not match FUNKE_TEST_GPU_ADAPTER";
					return false;
				}
			}
			outAdapter = std::move(ctx.Adapter);
			return true;
		}

		bool RequestAdapterSync(StartupTimings& timings) {
			FUNKE_PROFILE_SCOPE("WebGPU.AdapterInitialization");
			wgpu::Adapter adapter;
			std::string error;
			const char* testAdapter = g_Headless ? nullptr : std::getenv("FUNKE_TEST_GPU_ADAPTER");
			if (testAdapter && std::string_view(testAdapter) != "software" && std::string_view(testAdapter) != "hardware") {
				FNK_CORE_ERROR_TAG("WebGPUApi", "FUNKE_TEST_GPU_ADAPTER must be software or hardware");
				return false;
			}
			auto candidates = BackendCandidates();
			if (const char* testBackend = g_Headless ? nullptr : std::getenv("FUNKE_TEST_GPU_BACKEND")) {
				const std::string_view name(testBackend);
				wgpu::BackendType backend = wgpu::BackendType::Undefined;
				if (name == "Vulkan") backend = wgpu::BackendType::Vulkan;
				else if (name == "Direct3D12") backend = wgpu::BackendType::D3D12;
				else if (name == "Metal") backend = wgpu::BackendType::Metal;
				if (backend == wgpu::BackendType::Undefined) {
					FNK_CORE_ERROR_TAG("WebGPUApi", "Invalid FUNKE_TEST_GPU_BACKEND");
					return false;
				}
				candidates = { backend };
			}
#if defined(FNK_PLATFORM_WINDOWS)
			const char* disabled = std::getenv("FUNKE_DISABLE_GPU_ADAPTER_FAST_PATH");
			const bool software = testAdapter && std::string_view(testAdapter) == "software";
			const bool useFastPath = software || !disabled || std::string_view(disabled) != "1";
			if (!useFastPath) timings.AdapterPath = "disabled";
#endif

			for (wgpu::BackendType backend : candidates) {
				{
					FUNKE_PROFILE_SCOPE("WebGPU.PrepareRuntime");
					Timer timer;
					PrepareBackendRuntime(backend);
					timings.Runtime += timer.ElapsedMilliseconds();
				}
#if defined(FNK_PLATFORM_WINDOWS)
				if (useFastPath && (backend == wgpu::BackendType::D3D11 || backend == wgpu::BackendType::D3D12)) {
					dawn::native::d3d::RequestAdapterOptionsLUID luidOptions;
					Timer timer;
					const bool foundPreferred = TryGetPreferredAdapterLuid(luidOptions.adapterLUID, software);
					timings.AdapterSelection += timer.ElapsedMilliseconds();
					// Dawn preserves DXGI preference order for D3D but otherwise initializes every GPU.
					if (foundPreferred && TryRequestAdapter(backend, adapter, error, timings, &luidOptions)) {
						timings.AdapterPath = software ? "test-warp-luid" : "preferred-luid";
						g_Adapter = std::move(adapter);
						return true;
					}
					timings.AdapterPath = "fallback";
				}
#endif
				if (TryRequestAdapter(backend, adapter, error, timings)) {
					g_Adapter = std::move(adapter);
					return true;
				}

				FNK_CORE_WARN_TAG("WebGPUApi",
					"{} backend unavailable ({}); trying the next backend.",
					BackendTypeName(backend),
					error.empty() ? "no compatible GPU" : error);
			}

			FNK_CORE_ERROR_TAG("WebGPUApi", "RequestAdapter failed: {}",
				error.empty() ? "no compatible GPU" : error);
			return false;
		}

		bool RequestDeviceSync(StartupTimings& timings) {
			FUNKE_PROFILE_SCOPE("WebGPU.DeviceInitialization");
			wgpu::DeviceDescriptor desc{};
			static wgpu::FeatureName s_RequestedFeatures[1] = {};
			uint32_t requestedFeatureCount = 0;
			if (!g_Headless && g_Adapter && g_Adapter.HasFeature(wgpu::FeatureName::TimestampQuery)) {
				s_RequestedFeatures[requestedFeatureCount++] = wgpu::FeatureName::TimestampQuery;
			}
			desc.requiredFeatureCount = requestedFeatureCount;
			desc.requiredFeatures     = requestedFeatureCount > 0 ? s_RequestedFeatures : nullptr;
			g_StorageLightVolumes = false;
#if defined(FNK_PLATFORM_WINDOWS)
			// One storage buffer above the portable limit for the light probe volumes, see UsesStorageLightVolumes.
			constexpr uint32_t k_StorageBuffers = 9;
			wgpu::Limits requiredLimits{};
			wgpu::Limits adapterLimits{};
			wgpu::AdapterInfo adapterInfo{};
			if (g_Adapter && g_Adapter.GetInfo(&adapterInfo) == wgpu::Status::Success
				&& (adapterInfo.backendType == wgpu::BackendType::D3D12 || adapterInfo.backendType == wgpu::BackendType::D3D11)
				&& g_Adapter.GetLimits(&adapterLimits) == wgpu::Status::Success
				&& adapterLimits.maxStorageBuffersPerShaderStage >= k_StorageBuffers) {
				requiredLimits.maxStorageBuffersPerShaderStage = k_StorageBuffers;
				desc.requiredLimits = &requiredLimits;
				g_StorageLightVolumes = true;
			}
#endif
#if !defined(FNK_PLATFORM_WEB)
			// Dawn defaults to the browser's timer-privacy mitigation, which clears the low 16 bits of every GPU
			// timestamp: pass timings would only move in 65.536 us steps and short passes read as 0.
			static const char* const s_DisabledDeviceToggles[] = { "timestamp_quantization" };
			static wgpu::DawnTogglesDescriptor s_DeviceToggles{};
			s_DeviceToggles.disabledToggleCount = 1;
			s_DeviceToggles.disabledToggles = s_DisabledDeviceToggles;
			s_DeviceToggles.nextInChain = desc.nextInChain;
			desc.nextInChain = &s_DeviceToggles;
			// Compiled shaders/pipelines persist across launches instead of recompiling every start.
			static wgpu::DawnCacheDeviceDescriptor s_CacheDesc{};
			if (!g_Headless && PipelineDiskCache::Initialize()) {
				s_CacheDesc.isolationKey = "Funke";
				s_CacheDesc.loadDataFunction = &PipelineDiskCache::Load;
				s_CacheDesc.storeDataFunction = &PipelineDiskCache::Store;
				s_CacheDesc.nextInChain = desc.nextInChain;
				desc.nextInChain = &s_CacheDesc;
			}
#endif

			desc.SetUncapturedErrorCallback(
				[](const wgpu::Device&, wgpu::ErrorType type, wgpu::StringView msg) {
					const char* kind = "Unknown";
					switch (type) {
						case wgpu::ErrorType::Validation:  kind = "Validation";  break;
						case wgpu::ErrorType::OutOfMemory: kind = "OutOfMemory"; break;
						case wgpu::ErrorType::Internal:    kind = "Internal";    break;
						default: break;
					}
					FNK_CORE_ERROR_TAG("WebGPUApi", "WebGPU [{}]: {}",
						kind, FromStringView(msg));
				});
			desc.SetDeviceLostCallback(
				wgpu::CallbackMode::AllowSpontaneous,
				[](const wgpu::Device&, wgpu::DeviceLostReason reason, wgpu::StringView msg) {
					if (reason == wgpu::DeviceLostReason::Destroyed) {
						return;
					}
					FNK_CORE_ERROR_TAG("WebGPUApi", "Device lost ({}): {}",
						static_cast<int>(reason), FromStringView(msg));
				});

			struct DeviceCtx { wgpu::Device Device; std::string Error; };
			DeviceCtx ctx;

			wgpu::Future future{};
			{
				FUNKE_PROFILE_SCOPE("WebGPU.RequestDevice");
				Timer timer;
				future = g_Adapter.RequestDevice(
					&desc,
					wgpu::CallbackMode::WaitAnyOnly,
					[&ctx](wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView msg) {
						if (status == wgpu::RequestDeviceStatus::Success) {
							ctx.Device = std::move(device);
						} else {
							ctx.Error = FromStringView(msg);
						}
					});
				timings.DeviceRequest = timer.ElapsedMilliseconds();
			}

			wgpu::FutureWaitInfo wait{ future };
			{
				FUNKE_PROFILE_SCOPE("WebGPU.WaitDevice");
				Timer timer;
				g_Instance.WaitAny(1, &wait, UINT64_MAX);
				timings.DeviceWait = timer.ElapsedMilliseconds();
			}

			if (!ctx.Device) {
				FNK_CORE_ERROR_TAG("WebGPUApi", "RequestDevice failed: {}",
					ctx.Error.empty() ? "unknown" : ctx.Error);
				return false;
			}
			g_Device = std::move(ctx.Device);
			g_Queue  = g_Device.GetQueue();
			g_HasTimestampQuery = (requestedFeatureCount > 0);
			return true;
		}
	}

	namespace {
		void SetDllSearchDirectories() {
#if defined(FNK_PLATFORM_WINDOWS)
			// Dawn's bare-name LoadLibraryEx calls need default search directories on Windows 11 24H2.
			const BOOL didSetDirs = ::SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
			FNK_CORE_INFO_TAG("WebGPUApi", "Default DLL search directories: {} (last-error={})",
				didSetDirs ? "ok" : "FAIL",
				didSetDirs ? 0u : static_cast<uint32_t>(::GetLastError()));
#endif
		}

		void CreateInstance() {
			FUNKE_PROFILE_SCOPE("WebGPU.CreateInstance");
			// TimedWaitAny is REQUIRED: without it WaitAny rejects any non-zero timeout and adapter/device requests silently fail.
			const wgpu::InstanceFeatureName requiredFeatures[] = {
				wgpu::InstanceFeatureName::TimedWaitAny,
			};
			wgpu::InstanceDescriptor instanceDesc{};
			instanceDesc.requiredFeatureCount = 1;
			instanceDesc.requiredFeatures     = requiredFeatures;
			g_Instance = wgpu::CreateInstance(&instanceDesc);
		}

		// Joined by Init or Shutdown before anything reads the g_ handles it writes.
		std::thread g_DeviceThread;
		StartupTimings g_DeviceThreadTimings;
	}

	void RenderApi::BeginDeviceCreation() {
#if defined(FNK_PLATFORM_WINDOWS)
		if (g_Initialized || g_Instance || g_ProvidedInstance || g_DeviceThread.joinable()) return;
		// Tests pin an adapter or backend and expect the ordinary request sequence.
		for (const char* name : { "FUNKE_TEST_GPU_ADAPTER", "FUNKE_TEST_GPU_BACKEND", "FUNKE_DISABLE_GPU_ADAPTER_FAST_PATH" }) {
			if (std::getenv(name)) return;
		}
		// Direct3D picks its adapter without a surface; the other backends must see the window's first.
		const wgpu::BackendType first = BackendCandidates().front();
		if (first != wgpu::BackendType::D3D12 && first != wgpu::BackendType::D3D11) return;
		SetDllSearchDirectories();
		g_DeviceThreadTimings = {};
		try {
			g_DeviceThread = std::thread([first] {
				StartupTimings& timings = g_DeviceThreadTimings;
				Timer timer;
				CreateInstance();
				timings.Instance = timer.ElapsedMilliseconds();
				timer.Reset();
				PrepareBackendRuntime(first);
				timings.Runtime = timer.ElapsedMilliseconds();
				timer.Reset();
				dawn::native::d3d::RequestAdapterOptionsLUID luid;
				const bool found = g_Instance && TryGetPreferredAdapterLuid(luid.adapterLUID);
				timings.AdapterSelection = timer.ElapsedMilliseconds();
				std::string error;
				if (!found || !TryRequestAdapter(first, g_Adapter, error, timings, &luid) || !RequestDeviceSync(timings)) {
					// Init starts over with its fallbacks and reports what fails there.
					g_Queue = nullptr;
					g_Device = nullptr;
					g_Adapter = nullptr;
				}
				timings.AdapterPath = "preferred-luid (background)";
			});
		}
		catch (const std::system_error&) {}
#endif
	}

	void WebGPUDetail::FinishDeviceCreation() {
		if (g_DeviceThread.joinable()) g_DeviceThread.join();
	}

	bool RenderApi::Init(const GLInitSpecifications& spec) {
		if (g_Initialized) return false;
		FUNKE_PROFILE_SCOPE("WebGPU.Initialize");
		Timer startupTimer;
		StartupTimings timings;

		if (g_DeviceThread.joinable()) {
			FUNKE_PROFILE_SCOPE("WebGPU.WaitBackgroundDevice");
			FinishDeviceCreation();
			if (g_Device) timings = g_DeviceThreadTimings;
		}
		else SetDllSearchDirectories();
		const bool deviceReady = g_Instance && g_Adapter && g_Device;

		g_Headless = spec.Headless;
		g_ClearColor = spec.ClearColor;
		g_VsyncEnabled = Window::IsVsync();

		Window* win = Application::GetWindow();
		if (win) {
			g_BackbufferWidth  = static_cast<uint32_t>(win->GetWidth());
			g_BackbufferHeight = static_cast<uint32_t>(win->GetHeight());
		}
		if (g_BackbufferWidth == 0)  g_BackbufferWidth  = 1280;
		if (g_BackbufferHeight == 0) g_BackbufferHeight = 720;

		const bool provided = g_ProvidedInstance && g_ProvidedAdapter && g_ProvidedDevice;
		if (provided) {
			timings.AdapterPath = "provided";
			g_Instance = g_ProvidedInstance;
		}
		else if (!g_Instance) {
			Timer timer;
			CreateInstance();
			timings.Instance = timer.ElapsedMilliseconds();
		}
		if (!g_Instance) {
			FNK_CORE_ERROR_TAG("WebGPUApi", "wgpu::CreateInstance failed");
			return false;
		}

		if (!g_Headless) {
			FUNKE_PROFILE_SCOPE("WebGPU.CreateSurface");
			Timer timer;
			if (!CreateSurface()) { Shutdown(); return false; }
			timings.Surface = timer.ElapsedMilliseconds();
		}
		if (provided) {
			g_Adapter = g_ProvidedAdapter;
			g_Device  = g_ProvidedDevice;
			g_Queue   = g_Device.GetQueue();
			g_HasTimestampQuery = g_Device.HasFeature(wgpu::FeatureName::TimestampQuery);
		}
		else if (!deviceReady) {
			if (!RequestAdapterSync(timings)) { Shutdown(); return false; }
			if (!RequestDeviceSync(timings)) { Shutdown(); return false; }
		}
		{
			FUNKE_PROFILE_SCOPE("WebGPU.ConfigureSurface");
			Timer timer;
			ConfigureSurface(g_BackbufferWidth, g_BackbufferHeight);
			timings.Configure = timer.ElapsedMilliseconds();
		}

		wgpu::AdapterInfo info{};
		g_Adapter.GetInfo(&info);
		g_VendorString   = FromStringView(info.vendor);
		g_RendererString = FromStringView(info.device);
		g_DriverDescription = FromStringView(info.description);
		g_GraphicsApi    = MapGraphicsApi(info.backendType);
		g_GpuVendor      = MapGpuVendor(info.vendorID, g_VendorString, g_RendererString);
		g_VersionString  = std::string("WebGPU (Dawn) / ") + BackendTypeName(info.backendType)
			+ " / " + AdapterTypeName(info.adapterType);

		FNK_CORE_INFO_TAG("WebGPUApi",
			"WebGPU initialized — adapter='{}' vendor='{}' backend={} type={} backbuffer={}x{} format={}",
			g_RendererString, g_VendorString,
			BackendTypeName(info.backendType), AdapterTypeName(info.adapterType),
			g_BackbufferWidth, g_BackbufferHeight,
			static_cast<int>(g_SurfaceFormat));
		FNK_CORE_INFO_TAG("WebGPUApi",
			"Startup timings (ms): total={:.3f} runtime={:.3f} instance={:.3f} surface={:.3f} "
			"adapter-select={:.3f} adapter-request={:.3f} adapter-wait={:.3f} "
			"device-request={:.3f} device-wait={:.3f} configure={:.3f} adapter-path={} adapter-requests={}",
			startupTimer.ElapsedMilliseconds(), timings.Runtime, timings.Instance, timings.Surface,
			timings.AdapterSelection, timings.AdapterRequest, timings.AdapterWait,
			timings.DeviceRequest, timings.DeviceWait, timings.Configure, timings.AdapterPath, timings.AdapterRequests);

		g_Initialized = true;
		return true;
	}
} // namespace Funke
