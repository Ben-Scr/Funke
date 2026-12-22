group "Runtime"
local function Launcher(name, legacy)
    project(name)
    location "."
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    cdialect "C17"
    staticruntime "off"
    warnings "Extra"

    targetdir ("../bin/" .. outputdir .. "/Funke-Launcher")
    objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")

    if legacy then
        files { "src/**.cpp", "src/**.h", "src/**.hpp" }
        defines { "FNK_LEGACY_LAUNCHER" }
    else
        dofile(path.join(ROOT_DIR, "Funke-UILauncher/premake5.lua"))
        dependson { "Funke-Launcher-Legacy" }
    end

    -- icon.rc is a Windows resource (app icon); Linux has no .rc toolchain. Windows-only.
    filter "system:windows"
        -- UTF-8 process code page: the engine passes UTF-8 std::strings to std::filesystem and narrow Win32 APIs.
        files { "icon.rc", path.join(ROOT_DIR, "premake/Utf8CodePage.manifest") }
    filter {}

    UseDependencySet(Dependency.ToolingCommon)
    UseFunkeProfilerDependencies(true)
    defines(GetFunkeModuleDefines())
    ApplyFunkeEditorModuleDefine()
    defines { "FNK_IMPORT_DLL" }
    includedirs { "src" }
    -- See WriteFunkeEntityBitsConfigHeader() in the root premake5.lua.
    includedirs { FunkeEntityBitsConfigIncludeDir }

    -- The canonical target owns the shared bundle. The fallback needs no UI package.
    if not legacy then
        dependson { "Funke-Runtime", "Funke-CLI" }
        -- Same condition as the root script's include: CopyEngineSdk stages the editor the launcher opens.
        if FunkeModules.Editor and not FunkeIsolatedRoot then
            dependson { "Funke-UIEditor" }
        end
        dependson(FunkeManagedDependencies({ "Funke-ScriptCore", "Funke-PackageTool" }))
        postbuildcommands { CopyFunkeAssets, CopyFunkeEngineDll, CopySDL3SharedLib, CopyLauncherUI, CopyEngineSdk }
        if CopyDawnSharedLib ~= "" then postbuildcommands { CopyDawnSharedLib } end
        if CopyNetHostSharedLib ~= "" then postbuildcommands { CopyNetHostSharedLib } end
    end
    ApplyFunkeProfilerRuntime()

    filter "system:windows"
        -- See Funke-Engine/premake5.lua for the rationale on
        -- MultiProcessorCompile + /Zc:preprocessor.
        FunkeMultiProcessorCompile()
        buildoptions { "/utf-8", "/FS", "/Zc:preprocessor" }
        systemversion "latest"
        defines { "FNK_PLATFORM_WINDOWS" }

        if not legacy then postbuildcommands {
            '{COPYFILE} "' .. path.join(ROOT_DIR, "External/dotnet/lib/nethost.dll") .. '" "%{cfg.targetdir}/nethost.dll"'
        } end

    filter "system:linux"
        defines { "FNK_PLATFORM_LINUX" }
        linkoptions { "-Wl,-rpath,'$$ORIGIN'" }

    filter "system:macosx"
        defines { "FNK_PLATFORM_MACOS" }
        linkoptions { "-Wl,-rpath,@executable_path" }

    filter "configurations:Debug"
        runtime "Debug"
        symbols "On"
        defines { "FNK_DEBUG", "_DEBUG" }

    filter "configurations:Release"
        runtime "Release"
        optimize "On"
        symbols "On"
        defines { "FNK_RELEASE", "NDEBUG" }

    filter "configurations:Dist"
        runtime "Release"
        optimize "Full"
        symbols "Off"
        defines { "FNK_DIST", "NDEBUG" }

    filter { "system:windows", "configurations:Release or Dist" }
        kind "WindowedApp"
        defines { "FNK_WINDOWED_APP=1" }
        buildoptions { "/guard:cf" }
        linkoptions { "/DYNAMICBASE", "/NXCOMPAT", "/HIGHENTROPYVA", "/guard:cf" }

    filter {}

    -- Per-config libdirs for webgpu_dawn.lib (inherited via EngineCore-
    -- Render's Links). See ApplyDawnLibDirs in the root premake5.lua for
    -- the runtime-mismatch (LNK2038) rationale.
    ApplyDawnLibDirs("../")
end

Launcher("Funke-Launcher-Legacy", true)
Launcher("Funke-Launcher", false)
