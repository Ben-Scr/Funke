#include "pch.hpp"
// hostfxr / nethost only exist for the desktop .NET runtime; other platforms use a ScriptRuntimeHost backend.
#if FNK_PLATFORM_DESKTOP
#include "Scripting/DotNetHost.hpp"
#include "Core/Log.hpp"
#include "Core/Platform.hpp"
#include "Serialization/Path.hpp"

#include <nethost.h>
#include <hostfxr.h>
#include <coreclr_delegates.h>

#include <type_traits>

#include <cstdlib>

#ifdef FNK_PLATFORM_WINDOWS
#include <windows.h>
#define STR(s) L ## s
#else
#define STR(s) s
#endif

namespace Funke {

	static void HOSTFXR_CALLTYPE HostFxrErrorWriter(const char_t* message)
	{
#ifdef FNK_PLATFORM_WINDOWS
		const int size = WideCharToMultiByte(CP_UTF8, 0, message, -1, nullptr, 0, nullptr, nullptr);
		std::string utf8;
		if (size > 1) {
			utf8.resize(static_cast<size_t>(size), '\0');
			if (WideCharToMultiByte(CP_UTF8, 0, message, -1, utf8.data(), size, nullptr, nullptr) == size) {
				utf8.pop_back();
			}
			else {
				utf8.clear();
			}
		}
		FNK_CORE_ERROR_TAG("DotNetHost", "{}", utf8);
#else
		FNK_CORE_ERROR_TAG("DotNetHost", "{}", message);
#endif
	}

	// hostfxr: "The specified framework was not found" (the required .NET version is not installed).
	constexpr int k_FrameworkMissingFailure = static_cast<int>(0x80008096);

	// Players usually only see this: without it a missing runtime is just a line in a log file.
	static void ReportMissingDotNetRuntime()
	{
		constexpr const char* k_DownloadUrl = "https://dotnet.microsoft.com/download/dotnet/10.0";
		FNK_CORE_ERROR_TAG("DotNetHost",
			"The .NET 10 Runtime ({}) is not installed. Download it from {}", FNK_ARCH_NAME, k_DownloadUrl);
#if FNK_PLATFORM_DESKTOP
		static bool s_Shown = false;
		if (s_Shown || std::getenv("CI") != nullptr) return;
		s_Shown = true;
		const std::string arch = FNK_ARCH_NAME;
		const bool openDownload = Platform::ShowConfirmDialog(Platform::MessageBoxKind::Error,
			".NET Runtime required",
			"This application needs the Microsoft .NET 10 Runtime (" + arch + "), which is not installed on this computer.\n\n"
			"Open the download page now? Install \".NET Runtime 10.x (" + arch + ")\" and start the application again.");
		if (openDownload) {
			Platform::OpenUrl(k_DownloadUrl);
		}
#endif
	}

	static void* LoadLibraryFromPath(const char_t* path)
	{
#ifdef FNK_PLATFORM_WINDOWS
		return static_cast<void*>(LoadLibraryW(path));
#else
		return Platform::LoadSharedLibrary(std::filesystem::path(path));
#endif
	}

	static void* GetExport(void* lib, const char* name)
	{
#ifdef FNK_PLATFORM_WINDOWS
		return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib), name));
#else
		return Platform::GetSharedLibrarySymbol(lib, name);
#endif
	}

	static void FreeLibrary(void* lib)
	{
#ifdef FNK_PLATFORM_WINDOWS
		::FreeLibrary(static_cast<HMODULE>(lib));
#else
		Platform::UnloadSharedLibrary(lib);
#endif
	}

	static std::basic_string<char_t> ToHostFxrPath(const std::filesystem::path& path)
	{
		static_assert(std::is_same_v<DotNetHostChar, char_t>, "DotNetHostChar must match hostfxr char_t");
#ifdef FNK_PLATFORM_WINDOWS
		return path.wstring();
#else
		return path.string();
#endif
	}

	DotNetHost::~DotNetHost()
	{
		Close();
	}

	bool DotNetHost::LoadHostFxr(const std::filesystem::path& privateRoot)
	{
		if (m_HostFxrLib || m_HostContext || m_Initialized) {
			Close();
		}

#ifdef FNK_PLATFORM_WINDOWS
		// nethost.dll is delay-loaded; resolving it here turns a missing file into an error instead of a crash.
		if (!::LoadLibraryW(L"nethost.dll")) {
			FNK_CORE_ERROR_TAG("DotNetHost", "nethost.dll is missing next to the executable; C# scripts cannot run.");
			return false;
		}
#endif
		const auto root = ToHostFxrPath(privateRoot);
		get_hostfxr_parameters parameters{ sizeof(get_hostfxr_parameters), nullptr, root.c_str() };
		std::vector<char_t> hostfxrPath(1024);
		size_t pathSize = hostfxrPath.size();
		int rc = get_hostfxr_path(hostfxrPath.data(), &pathSize, root.empty() ? nullptr : &parameters);
		if (rc != 0 && pathSize > hostfxrPath.size() && pathSize < 1024 * 1024) {
			hostfxrPath.resize(pathSize);
			rc = get_hostfxr_path(hostfxrPath.data(), &pathSize, root.empty() ? nullptr : &parameters);
		}
		if (rc != 0)
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Failed to find hostfxr: error 0x{:x}", static_cast<unsigned>(rc));
			if (root.empty()) ReportMissingDotNetRuntime();
			else FNK_CORE_ERROR_TAG("DotNetHost", "Bundled .NET runtime is incomplete: {}", Path::ToUtf8(privateRoot));
			return false;
		}

		m_HostFxrLib = LoadLibraryFromPath(hostfxrPath.data());
		if (!m_HostFxrLib)
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Failed to load hostfxr library");
			return false;
		}

		m_InitFn = GetExport(m_HostFxrLib, "hostfxr_initialize_for_runtime_config");
		m_GetDelegateFn = GetExport(m_HostFxrLib, "hostfxr_get_runtime_delegate");
		m_CloseFn = GetExport(m_HostFxrLib, "hostfxr_close");
		m_SetErrorWriterFn = GetExport(m_HostFxrLib, "hostfxr_set_error_writer");

		if (!m_InitFn || !m_GetDelegateFn || !m_CloseFn)
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Failed to resolve hostfxr exports");
			Close();
			return false;
		}

		return true;
	}

	bool DotNetHost::Initialize(const std::filesystem::path& runtimeConfigPath)
	{
		if (m_Initialized)
		{
			FNK_CORE_WARN_TAG("DotNetHost", "Already initialized");
			return true;
		}

		std::error_code pathError;
		const auto candidateRoot = std::filesystem::absolute(runtimeConfigPath, pathError).parent_path() / "dotnet";
		if (pathError) return false;
		const auto privateRoot = std::filesystem::exists(candidateRoot, pathError) ? candidateRoot : std::filesystem::path{};
		if (pathError) return false;
		if (privateRoot.empty() && std::filesystem::exists(candidateRoot.parent_path() / ".funke-dotnet-runtime", pathError)) {
			FNK_CORE_ERROR_TAG("DotNetHost", "Bundled .NET runtime is missing: {}", Path::ToUtf8(candidateRoot));
			return false;
		}
		if (pathError) return false;
		if (!LoadHostFxr(privateRoot))
			return false;

		if (m_SetErrorWriterFn)
		{
			auto setErrorWriter = reinterpret_cast<hostfxr_set_error_writer_fn>(m_SetErrorWriterFn);
			setErrorWriter(HostFxrErrorWriter);
		}

		auto initFn = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(m_InitFn);
		std::basic_string<char_t> configPath = ToHostFxrPath(runtimeConfigPath);

		// rc 0/1/2 are all success codes; only negative rc indicates failure.
		const auto root = ToHostFxrPath(privateRoot);
		hostfxr_initialize_parameters parameters{ sizeof(hostfxr_initialize_parameters), nullptr, root.c_str() };
		int rc = initFn(configPath.c_str(), root.empty() ? nullptr : &parameters, &m_HostContext);
		if (rc < 0 || !m_HostContext)
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Failed to initialize .NET runtime: 0x{:x}", static_cast<unsigned>(rc));
			if (rc == k_FrameworkMissingFailure && root.empty()) ReportMissingDotNetRuntime();
			Close();
			return false;
		}

		auto getDelegateFn = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(m_GetDelegateFn);

		rc = getDelegateFn(m_HostContext,
			hdt_load_assembly_and_get_function_pointer,
			&m_LoadAssemblyAndGetFunctionPointer);

		if (rc != 0 || !m_LoadAssemblyAndGetFunctionPointer)
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Failed to get load_assembly delegate: 0x{:x}", static_cast<unsigned>(rc));
			Close();
			return false;
		}

		// The runtime stays loaded without its init context. Closing it later from static teardown runs after
		// hostfxr's own globals are gone on Linux / macOS ("Invalid host context handle marker").
		reinterpret_cast<hostfxr_close_fn>(m_CloseFn)(m_HostContext);
		m_HostContext = nullptr;

		m_Initialized = true;
		if (!privateRoot.empty()) FNK_CORE_INFO_TAG("DotNetHost", "Using bundled .NET runtime: {}", Path::ToUtf8(privateRoot));
		FNK_CORE_INFO_TAG("DotNetHost", "CoreCLR runtime initialized successfully");
		return true;
	}

	bool DotNetHost::LoadAssemblyAndGetFunction(
		const std::filesystem::path& assemblyPath,
		const DotNetHostChar* typeName,
		const DotNetHostChar* methodName,
		const DotNetHostChar* delegateType,
		void** outFunctionPtr)
	{
		if (!m_Initialized || !m_LoadAssemblyAndGetFunctionPointer)
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Runtime not initialized");
			return false;
		}

		auto loadFn = reinterpret_cast<load_assembly_and_get_function_pointer_fn>(
			m_LoadAssemblyAndGetFunctionPointer);

		// hostfxr requires canonical absolute paths
		if (!std::filesystem::exists(assemblyPath))
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Assembly path does not exist: {}", assemblyPath.string());
			return false;
		}
		auto canonPath = std::filesystem::canonical(assemblyPath);
		std::basic_string<char_t> asmPath = ToHostFxrPath(canonPath);

		int rc = loadFn(
			asmPath.c_str(),
			typeName,
			methodName,
			delegateType,
			nullptr,       // reserved
			outFunctionPtr
		);

		// load_assembly rc: 0=success only (unlike hostfxr_initialize which treats 1/2 as benign); do not normalize.
		if (rc != 0 || !*outFunctionPtr)
		{
			FNK_CORE_ERROR_TAG("DotNetHost", "Failed to load assembly function: 0x{:x}", static_cast<unsigned>(rc));
			return false;
		}

		return true;
	}

	void DotNetHost::Close()
	{
		if (m_HostContext && m_CloseFn)
		{
			auto closeFn = reinterpret_cast<hostfxr_close_fn>(m_CloseFn);
			closeFn(m_HostContext);
			m_HostContext = nullptr;
		}

		if (m_HostFxrLib)
		{
			Funke::FreeLibrary(m_HostFxrLib);
			m_HostFxrLib = nullptr;
		}

		m_Initialized = false;
		m_LoadAssemblyAndGetFunctionPointer = nullptr;
		m_InitFn = nullptr;
		m_GetDelegateFn = nullptr;
		m_CloseFn = nullptr;
		m_SetErrorWriterFn = nullptr;
	}

} // namespace Funke

#endif // FNK_PLATFORM_DESKTOP
