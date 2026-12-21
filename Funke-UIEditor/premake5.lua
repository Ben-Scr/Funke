-- Funke UI Editor: the editor shell rebuilt in C++ on the Funke.UI package, without ImGui.
project "Funke-UIEditor"
    location (FunkeProjectLocation("Funke-UIEditor", "."))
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

    -- The editor's UI-free undo commands, compiled in directly as Funke-CLI and the editor tests do.
    files
    {
        path.join(ROOT_DIR, "Funke-Editor/src/Undo/UndoStack.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Undo/InspectorEditCommand.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Undo/Transform3DEditCommand.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Undo/TransformEditCommand.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Undo/StructureEditCommand.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Undo/StructureReferenceSnapshot.cpp"),
        -- Shared translation document, index and file history, without the ImGui panel.
        path.join(ROOT_DIR, "Funke-Editor/src/Gui/StringTableDocument.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Gui/PrefabAuthoring.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Gui/PrefabThumbnailCache.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Gui/AssetPreview3DCache.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Gui/AssetPreview3DCore.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/EditorCamera3D.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Undo/AssetFileHistory.cpp"),
        -- Share source discovery and field metadata with the original inspector.
        path.join(ROOT_DIR, "Funke-Editor/src/Scripting/ScriptInspectionProperties.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Scripting/NativeScriptFieldProperties.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Scripting/ScriptDiscovery.cpp"),
        -- The original editor's log navigation and configured code editor.
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/LogSource.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/ExternalEditor.cpp"),
        -- The Animation window's edit-mode clip preview and record-mode change detection.
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/AnimationPreview.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/SpriteSlicing.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Gui/AsyncTexturePreview.cpp"),
        -- The game build pipeline for the Build window: the same UI-free sources Funke-CLI compiles.
        path.join(ROOT_DIR, "Funke-Editor/src/Build/GameBuilder.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Build/SerializedAssetExport.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Build/DotNetRuntimeBundle.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/BuildAssetPruning.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/FunkePackageInstaller.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/PackageUpdateTransaction.cpp"),
        path.join(ROOT_DIR, "Funke-Editor/src/Editor/PlatformBuilder.cpp")
    }
    includedirs { "src", path.join(ROOT_DIR, "Funke-Editor/src") }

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
    files { path.join(ROOT_DIR, "Funke-Editor/src/Gui/MarkdownParser.cpp") }
    includedirs { path.join(ROOT_DIR, "External/md4c") }
    links { "Pkg.Funke.UI.Native", "MD4C" }
    dependson { "Pkg.Funke.UI.Native" }
    if FunkeModules.FullCompatibility then
        dependson { "Funke-Runtime" }
    end
    dependson(FunkeManagedDependencies({ "Funke-ScriptCore" }))

    postbuildcommands
    {
        CopyFunkeAssets,
        CopyFunkeEngineDll,
        CopySDL3SharedLib,
        CopySharedLibFile(path.join(ROOT_DIR, "bin/" .. outputdir, "Pkg.Funke.UI.Native", "Pkg.Funke.UI.Native.dll"),
            "%{cfg.targetdir}/Pkg.Funke.UI.Native.dll")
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
