group "Runtime"
-- Project creation, solution / package builds, the package manager and the Editor Bridge.
-- Editor, Launcher, CLI and tests link it; shipped games never do, so none of it is in Funke-Engine.dll.
project "Funke-Tooling"
    location (FunkeProjectLocation("Funke-Tooling", "."))
    kind "StaticLib"
    language "C++"
    cppdialect "C++20"
    cdialect "C17"
    staticruntime "off"
    warnings "Extra"

    targetdir ("../bin/" .. outputdir .. "/%{prj.name}")
    objdir ("../bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "src/**.cpp",
        "src/**.h",
        "src/**.hpp"
    }

    -- The engine's own precompiled header (Funke-Engine/src/pch.hpp), built once for this lib.
    pchheader "pch.hpp"
    pchsource "src/pch.cpp"

    -- NoLink: lib.exe would otherwise archive webgpu_dawn.lib and friends into this lib (see Funke-EditorRuntime).
    UseDependencySetNoLink(Dependency.EngineSelectedModules)
    UseFunkeProfilerDependencies(false)
    defines(GetFunkeModuleDefines())
    ApplyFunkeEditorModuleDefine()

    -- FUNKE_API is dllimport here: engine symbols come from Funke-Engine.dll.
    defines { "FNK_IMPORT_DLL" }

    includedirs { "src" }
    includedirs { FunkeEntityBitsConfigIncludeDir }

    filter "system:windows"
        FunkeMultiProcessorCompile()
        buildoptions { "/utf-8", "/FS", "/Zc:preprocessor" }
        systemversion "latest"
        defines { "FNK_PLATFORM_WINDOWS" }

    filter "system:linux"
        defines { "FNK_PLATFORM_LINUX" }

    filter "system:macosx"
        defines { "FNK_PLATFORM_MACOS" }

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

    filter {}
