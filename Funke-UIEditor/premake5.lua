-- Funke Editor: the editor shell rebuilt in C++ on the Funke.UI package, with ImGui compatibility for native package inspectors.
project "Funke-Editor"
    location (FunkeProjectLocation("Funke-Editor", "."))
    kind "ConsoleApp"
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

    -- Everything the editors share that has no UI: undo, scripting, prefabs, previews, bridge and game builds.
    files { path.join(ROOT_DIR, "Funke-EditorCore/src/**.cpp"), path.join(ROOT_DIR, "Funke-EditorCore/src/**.hpp") }
    includedirs { "src", path.join(ROOT_DIR, "Funke-EditorCore/src") }

    filter "system:windows"
        -- UTF-8 process code page: the engine passes UTF-8 std::strings to std::filesystem and narrow Win32 APIs.
        files { "icon.rc", path.join(ROOT_DIR, "premake/Utf8CodePage.manifest") }
    filter {}

    -- Funke-Tooling: ProjectTooling (MSBuild and dotnet lookup) and the package installer the build pipeline uses.
    UseDependencySet(Dependency.ToolingCommon)
    UseFunkeProfilerDependencies(true)
    defines(GetFunkeModuleDefines())
    ApplyFunkeEditorModuleDefine()
    defines { "FNK_IMPORT_DLL" }
    includedirs { FunkeEntityBitsConfigIncludeDir }

    -- The UI package's native layer is linked directly and registered as a linked package before the engine
    -- starts, so PackageHost runs its FunkePackage_OnLoad once and never loads a second copy of the DLL.
    includedirs { path.join(ROOT_DIR, "packages/Funke.UI/include") }
    includedirs { path.join(ROOT_DIR, "External/md4c") }
    links { "Pkg.Funke.UI.Native", "MD4C" }
    dependson { "Pkg.Funke.UI.Native" }
    if FunkeModules.FullCompatibility then
        dependson { "Funke-Runtime" }
    end
    dependson(FunkeManagedDependencies({ "Funke-ScriptCore", "Funke-PackageTool" }))

    postbuildcommands
    {
        CopyFunkeAssets,
        CopyFunkeEngineDll,
        CopySDL3SharedLib,
        CopyLauncherUI
    }
    if CopyDawnSharedLib ~= "" then postbuildcommands { CopyDawnSharedLib } end
    if CopyNetHostSharedLib ~= "" then postbuildcommands { CopyNetHostSharedLib } end
    postbuildcommands(CopyScriptCoreArtifacts)
    postbuildcommands(CopyScriptCompilerArtifacts)
    ApplyFunkeProfilerRuntime()

    filter "system:windows"
        postbuildcommands {
            '{COPYFILE} "' .. path.join(ROOT_DIR, "External/dotnet/lib/nethost.dll") .. '" "%{cfg.targetdir}/nethost.dll"'
        }
        FunkeMultiProcessorCompile()
        buildoptions { "/utf-8", "/FS", "/Zc:preprocessor" }
        systemversion "latest"
        links { "%{Library.GDI32}" }
        defines { "FNK_PLATFORM_WINDOWS" }

    filter "system:linux"
        defines { "FNK_PLATFORM_LINUX" }
        linkoptions { "-Wl,-rpath,'$$ORIGIN'" }

    filter "system:macosx"
        defines { "FNK_PLATFORM_MACOS" }
        linkoptions { "-Wl,-rpath,@executable_path" }
        files { path.join(ROOT_DIR, "Funke-EditorCore/src/Gui/MacFileDrag.mm") }
        links { "Cocoa.framework" }

    -- X11 headers define None, Bool and Status.
    filter { "files:**/X11FileDrag.cpp" }
        FunkeNoPCH()

    filter { "system:macosx", "files:**.mm" }
        FunkeNoPCH()
        buildoptions { "-fobjc-arc" }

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
        symbols "On"
        defines { "FNK_DIST", "NDEBUG" }

    filter { "system:windows", "configurations:Release or Dist" }
        kind "WindowedApp"
        defines { "FNK_WINDOWED_APP=1" }
        buildoptions { "/guard:cf" }
        linkoptions { "/DYNAMICBASE", "/NXCOMPAT", "/HIGHENTROPYVA", "/guard:cf" }

    filter {}

    ApplyDawnLibDirs("../")
