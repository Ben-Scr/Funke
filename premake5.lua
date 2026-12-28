newoption { trigger = "module-validation", description = "Include backend-independent module smoke tests in this workspace." }

newoption
{
    trigger = "core-validation",
    description = "Generate an isolated core-only Engine workspace for CI validation."
}

ROOT_DIR = os.realpath(_MAIN_SCRIPT_DIR)
FunkeCoreValidationRoot = _OPTIONS["core-validation"]
    and path.join(ROOT_DIR, "premake/generated/core")
    or nil

-- Optional engine feature modules (Funke.2D, Funke.3D). Their source lists live in
-- Funke-Engine/EngineModules.json, shared with cmake/FunkeEngine.cmake.
FunkeFeatureModules = json.decode(io.readfile(path.join(ROOT_DIR, "Funke-Engine/EngineModules.json"))).modules
for _, featureModule in ipairs(FunkeFeatureModules) do
    newoption
    {
        trigger = "without-" .. featureModule.option,
        description = "Build a runtime variant without the " .. featureModule.id .. " engine module (isolated workspace under premake/generated/variant-*)."
    }
end

-- Script languages (Funke.Scripting.CSharp, Funke.Scripting.Bolt), key "scripting" of the same file.
FunkeScriptLanguages = json.decode(io.readfile(path.join(ROOT_DIR, "Funke-Engine/EngineModules.json"))).scripting
for _, language in ipairs(FunkeScriptLanguages) do
    newoption
    {
        trigger = "without-" .. language.option,
        description = "Build a runtime variant without the " .. language.id .. " script language host (isolated workspace under premake/generated/variant-*)."
    }
end

-- Runtime features (Funke.TextShaping), key "features": left out like a language, by a -no<option> id suffix.
FunkeRuntimeFeatures = json.decode(io.readfile(path.join(ROOT_DIR, "Funke-Engine/EngineModules.json"))).features
for _, feature in ipairs(FunkeRuntimeFeatures) do
    newoption
    {
        trigger = "without-" .. feature.option,
        description = "Build a runtime variant without the " .. feature.id .. " runtime feature (isolated workspace under premake/generated/variant-*)."
    }
end

local function ResolveFunkeEngineVariant()
    local byId = {}
    for _, featureModule in ipairs(FunkeFeatureModules) do
        featureModule.Enabled = not _OPTIONS["without-" .. featureModule.option]
        byId[featureModule.id] = featureModule
    end
    for _, featureModule in ipairs(FunkeFeatureModules) do
        for _, dependency in ipairs(featureModule.dependencies or {}) do
            if not byId[dependency].Enabled then featureModule.Enabled = false end
        end
    end
    local included, excludedAny = {}, false
    for _, featureModule in ipairs(FunkeFeatureModules) do
        if featureModule.Enabled then table.insert(included, featureModule.option)
        else excludedAny = true end
    end
    local worldId = excludedAny and ("v2-" .. (#included > 0 and table.concat(included, "-") or "nomodules")) or nil
    -- Existing ids stay as they are; a variant without a language appends -no<language> (v2-all-nobolt, v2-2d-nocsharp-nobolt).
    local languageSuffix = ""
    for _, language in ipairs(FunkeScriptLanguages) do
        language.Enabled = not _OPTIONS["without-" .. language.option]
        if not language.Enabled then languageSuffix = languageSuffix .. "-no" .. language.option end
    end
    for _, feature in ipairs(FunkeRuntimeFeatures) do
        feature.Enabled = not _OPTIONS["without-" .. feature.option]
        if not feature.Enabled then languageSuffix = languageSuffix .. "-no" .. feature.option end
    end
    if languageSuffix == "" then return worldId end
    return (worldId or "v2-all") .. languageSuffix
end

-- A variant only builds the engine + runtime a game ships, into its own workspace and output
-- folders, so it never overwrites the full-engine projects the editor uses.
FunkeEngineVariant = ResolveFunkeEngineVariant()
FunkeVariantRoot = FunkeEngineVariant
    and path.join(ROOT_DIR, "premake/generated/variant-" .. FunkeEngineVariant)
    or nil
if FunkeVariantRoot and FunkeCoreValidationRoot then
    error("--without-* module options cannot be combined with --core-validation")
end
FunkeIsolatedRoot = FunkeCoreValidationRoot or FunkeVariantRoot

-- Project files go to the isolated workspace root when one is active.
function FunkeProjectLocation(projectName, defaultLocation)
    if FunkeIsolatedRoot then
        return path.join(FunkeIsolatedRoot, projectName)
    end
    return defaultLocation
end

function IsFunkeScriptLanguageEnabled(languageName)
    for _, language in ipairs(FunkeScriptLanguages) do
        if language.language == languageName then
            return language.Enabled
        end
    end
    error("Unknown script language '" .. tostring(languageName) .. "'")
end

function IsFunkeRuntimeFeatureEnabled(featureId)
    for _, feature in ipairs(FunkeRuntimeFeatures) do
        if feature.id == featureId then
            return feature.Enabled
        end
    end
    error("Unknown runtime feature '" .. tostring(featureId) .. "'")
end

function IsFunkeFeatureModuleEnabled(moduleId)
    for _, featureModule in ipairs(FunkeFeatureModules) do
        if featureModule.id == moduleId then
            return featureModule.Enabled
        end
    end
    error("Unknown engine feature module '" .. tostring(moduleId) .. "'")
end

include "premake/compat.lua"
include "premake/architecture.lua"

workspace "Funke"
    FunkeApplyArchitecture()
    startproject ((FunkeCoreValidationRoot and "Funke-Engine") or (FunkeVariantRoot and "Funke-Runtime") or "Funke-Launcher")

    if FunkeIsolatedRoot then
        location(FunkeIsolatedRoot)
    end

    configurations
    {
        "Debug",
        "Release",
        "Dist"
    }

    filter { "system:windows", "language:C++" }
        toolset "v143"
        defines { "SPDLOG_WCHAR_FILENAMES" }

    filter { "system:windows", "language:C++" }
        -- /Z7 (DebugInformationFormat=OldStyle) instead of premake's defaults:
        -- /ZI (Edit & Continue) for Debug and /Zi for Release.
        --
        -- /ZI is the most memory-hungry debug-info format and nothing in this
        -- repo uses Edit & Continue. More importantly, both /ZI and /Zi funnel
        -- every cl.exe through mspdbsrv.exe to serialise writes into a single
        -- vc143.pdb per project. That is a parallelism bottleneck and the
        -- source of `error C2471: cannot update program database` whenever
        -- several projects compiled at once -- the reason whole-solution
        -- builds had to run serially.
        --
        -- /Z7 embeds debug info directly in each .obj, so compilers never
        -- contend for a PDB. The linker still emits a complete PDB for the
        -- final binary, so breakpoints and stack traces are unchanged.
        -- Trade-off: .obj files grow, so bin-int/ gets bigger. Dist needs it
        -- too: the engine and the player ship with symbols, and exports compile
        -- them while other builds may start or stop the shared mspdbsrv.exe
        -- (C1090, or a vc143.pdb that stays locked after a cancelled build).
        debugformat "c7"

    filter { "system:linux", "language:C++" }
        -- GCC rejects a member named identically to its type (e.g. the
        -- WindowSpecification / Log::Entry::Level fields in core headers) as a
        -- [-Wchanges-meaning] error, where MSVC accepts it. It is functionally
        -- harmless scope pedantry, so silence it for the whole GCC/Linux build
        -- rather than renaming widely-used API members.
        buildoptions { "-Wno-changes-meaning" }

    filter { "system:macosx", "language:C++" }
        -- App packaging expands library paths when moving binaries into MacOS and Frameworks.
        linkoptions { "-Wl,-headerpad_max_install_names" }

    filter "system:linux"
        -- Every Linux artifact ultimately links into libFunke-Engine.so, so all
        -- static deps (ImGui, Box2D, ...) must be position-
        -- independent. Set it workspace-wide so no dependency is missed (Tracy
        -- already sets it locally; this is harmless there).
        pic "On"

    -- Run before package ABI hashes and runtime copies. Debug builds keep their symbols inline.
    filter { "system:linux", "configurations:Release or Dist", "kind:SharedLib or ConsoleApp or WindowedApp" }
        linkoptions { "-Wl,--build-id=sha1" }
        postbuildcommands {
            FunkePython() .. ' "' .. path.join(ROOT_DIR, "scripts/split_linux_symbols.py") ..
                '" "%{cfg.buildtarget.abspath}" "' .. path.join(ROOT_DIR, "bin/PrivateSymbols/Linux") .. '"'
        }

    filter {}

newoption
{
    trigger = "sanitize",
    description = "Instrument Linux Debug native targets with AddressSanitizer and UndefinedBehaviorSanitizer."
}

newoption
{
    trigger = "coverage",
    description = "Instrument an isolated Linux Debug native build for gcov/lcov coverage."
}

if _OPTIONS["core-validation"] and _OPTIONS["module-profile"] ~= "core" then
    error("--core-validation requires --module-profile=core")
end
if _OPTIONS["core-validation"] and (_OPTIONS["sanitize"] or _OPTIONS["coverage"]) then
    error("--core-validation cannot be combined with instrumentation variants")
end
if _OPTIONS["sanitize"] and _OPTIONS["coverage"] then
    error("--sanitize and --coverage use separate isolated build variants")
end

local outputVariant = _OPTIONS["sanitize"] and "-sanitized"
    or (_OPTIONS["coverage"] and "-coverage")
    or (_OPTIONS["core-validation"] and "-core")
    or (FunkeEngineVariant and ("-" .. FunkeEngineVariant) or "")
outputdir = "%{cfg.buildcfg}-%{cfg.system}-" .. FunkeArchitecture .. outputVariant
-- Module-independent outputs (ScriptCore) that a runtime variant reuses from the full build.
outputdirFull = "%{cfg.buildcfg}-%{cfg.system}-" .. FunkeArchitecture

if (_OPTIONS["sanitize"] or _OPTIONS["coverage"]) and os.target() ~= "linux" then
    error("--sanitize and --coverage are supported only for Linux targets")
end

if _OPTIONS["sanitize"] then
    filter { "system:linux", "language:C++", "configurations:Debug" }
        buildoptions {
            "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer",
            "-fno-sanitize-recover=all"
        }
        linkoptions { "-fsanitize=address,undefined", "-fno-sanitize-recover=all" }
        -- ufbx shifts by unmasked counts on x64 unless it knows about UBSan; GCC 13 offers no macro to detect it.
        defines { "UFBX_UBSAN=1" }
    filter {}
end

if _OPTIONS["coverage"] then
    filter { "system:linux", "language:C++", "configurations:Debug" }
		buildoptions { "--coverage", "-fprofile-update=atomic", "-fno-omit-frame-pointer" }
        linkoptions { "--coverage" }
    filter {}
end

newoption
{
    trigger = "with-imgui-demo",
    description = "Include imgui_demo.cpp in the ImGui static library project."
}

newoption
{
    trigger = "module-profile",
    value = "PROFILE",
    description = "Funke module profile: full (default compatibility), core, or custom. Supplying any --with-* option without this flag selects custom.",
    allowed =
    {
        { "full", "Compatibility profile: render, audio, physics, scripting, editor, and FUNKE_ALL_MODULES." },
        { "core", "Core-only profile: no optional module defines or third-party module dependencies." },
        { "custom", "Core-equivalent with no module flags, or the complete application surface with --with-editor." }
    }
}

newoption { trigger = "with-render", description = "Select render in a custom profile; currently requires --with-editor." }
newoption { trigger = "with-audio", description = "Select audio in a custom profile; currently requires --with-editor." }
newoption { trigger = "with-physics", description = "Select physics in a custom profile; currently requires --with-editor." }
newoption { trigger = "with-scripting", description = "Enable scripting; custom profiles also require --with-editor." }
newoption { trigger = "with-editor", description = "Enable the editor and implicitly enable render, audio, physics, and scripting." }

newoption
{
    trigger = "funke-project",
    value = "PATH",
    description = "Absolute path to a Funke project whose entityBits setting should configure the engine build. Project-local packages use premake/project-packages.lua."
}

newoption
{
    trigger = "no-profiler",
    description = "Strip the Funke profiler from every configuration. By default, Tracy and the profiler panel are available in Debug/Release; Dist is always profiler-free."
}

-- The engine has exactly one graphics backend (WebGPU via Dawn); the
-- runtime D3D12/Vulkan/Metal choice underneath Dawn is selected by Dawn
-- itself based on the adapter request in WebGPUApiDevice.cpp::RequestAdapterSync.

-- Controls whether development configurations offer profiler support; Dist is always stripped.
FunkeProfiler = {}
FunkeProfiler.Enabled = not _OPTIONS["no-profiler"] and not FunkeCoreValidationRoot

require("premake/fix_csharp_platforms")

-- Surface DawnLayout (include / lib / define paths to the pre-built
-- webgpu_dawn.lib) BEFORE Dependencies.lua is loaded so EngineCoreRender
-- can splice the layout's lists into its own. dawn.lua is always loaded
-- — WebGPU is the only RHI, so a missing External/dawn/ checkout is a
-- real configuration error (scripts/dawn/SetupDawn.bat fixes it).
include "premake/dependencies/dawn.lua"
include "premake/dependencies/sdl3.lua"

include "Dependencies.lua"

local function HasExplicitModuleOption()
    return _OPTIONS["with-render"]
        or _OPTIONS["with-audio"]
        or _OPTIONS["with-physics"]
        or _OPTIONS["with-scripting"]
        or _OPTIONS["with-editor"]
end

local function ResolveFunkeModules()
    local profile = _OPTIONS["module-profile"]
    if not profile then
        profile = HasExplicitModuleOption() and "custom" or "full"
    end

    local modules =
    {
        Profile = profile,
        FullCompatibility = profile == "full",
        Render = false,
        Audio = false,
        Physics = false,
        Scripting = false,
        Editor = false
    }

    if profile == "full" then
        modules.Render = true
        modules.Audio = true
        modules.Physics = true
        modules.Scripting = true
        modules.Editor = true
    elseif profile == "custom" then
        modules.Render = _OPTIONS["with-render"] or false
        modules.Audio = _OPTIONS["with-audio"] or false
        modules.Physics = _OPTIONS["with-physics"] or false
        modules.Scripting = _OPTIONS["with-scripting"] or false
        modules.Editor = _OPTIONS["with-editor"] or false
    end

    if modules.Editor then
        modules.Render = true
        modules.Audio = true
        modules.Physics = true
        modules.Scripting = true
    end

    if profile == "custom" and modules.Scripting and not modules.Editor then
        error("--with-scripting requires --with-editor in a custom module profile.")
    end

    if profile == "custom"
        and (modules.Render or modules.Audio or modules.Physics or modules.Scripting)
        and not modules.Editor then
        error("Partial custom module profiles are not supported; use --module-profile=core or add --with-editor (which enables the complete application surface).")
    end

    if FunkeVariantRoot and profile ~= "full" then
        error("--without-* module options build a full-profile runtime variant; drop --module-profile/--with-*")
    end

    -- Feature modules sit on top of the application surface; a core build has neither.
    local hasApplicationSurface = modules.Render
    modules.TwoD = hasApplicationSurface and IsFunkeFeatureModuleEnabled("Funke.2D")
    modules.ThreeD = hasApplicationSurface and IsFunkeFeatureModuleEnabled("Funke.3D")
    modules.Physics2D = modules.Physics and modules.TwoD and IsFunkeFeatureModuleEnabled("Funke.Physics2D")
    modules.Physics3D = modules.Physics and modules.ThreeD and IsFunkeFeatureModuleEnabled("Funke.Physics3D")
    modules.CSharp = modules.Scripting and IsFunkeScriptLanguageEnabled("csharp")
    modules.Bolt = modules.Scripting and IsFunkeScriptLanguageEnabled("bolt")
    modules.TextShaping = modules.Render and IsFunkeRuntimeFeatureEnabled("Funke.TextShaping")

    return modules
end

FunkeModules = ResolveFunkeModules()

-- The engine itself no longer depends on ImGui (the editor application owns its own
-- ImGui context as a Layer). EngineCoreEditor is therefore consumed only by the
-- editor and launcher executables, not by the engine static library.
--
-- Exception: engine.dll hosts the WebGPU-side ImGui backend
-- (Gui/ImGuiImplWebGPU.cpp, a thin wrapper around the official
-- imgui_impl_wgpu). It touches the wgpu::Device that lives in
-- WebGPUApi.cpp's TU, so it has to compile in the same module. The
-- consumer's ImGuiContext is synced into engine.dll's ImGui copy through
-- PackageImGuiBridge at every backend entry point (same pattern packages
-- already use).
Dependency.EngineSelectedModules = MergeDependencySets(
    Dependency.EngineCore,
    FunkeModules.Render and Dependency.EngineCoreEditor or nil,
    FunkeModules.Render and Dependency.EngineCoreRender or nil,
    FunkeModules.Audio and Dependency.EngineCoreAudio or nil,
    FunkeModules.Physics2D and Dependency.EngineCorePhysics2D or nil,
    FunkeModules.Physics3D and Dependency.EngineCorePhysics3D or nil,
    FunkeModules.CSharp and Dependency.EngineCoreScripting or nil,
    Dependency.EngineCoreLinuxSystem
)

Dependency.EditorRuntimeCommon = MergeDependencySets(
    {
        -- Funke-EditorRuntime is the StaticLib that holds shared editor /
        -- launcher scaffolding (custom titlebar, ImGui context bring-up).
        -- Both consumers compile and link the same source via this dep
        -- set instead of duplicating the files into each binary.
        IncludeDirs = { "%{IncludeDir.FunkeEditorRuntime}" },
        DependsOn = { "Funke-Engine", "Funke-EditorRuntime" },
        Links = { "Funke-Engine", "Funke-EditorRuntime" }
    },
    Dependency.EngineSelectedModules,
    FunkeModules.Editor and Dependency.EngineCoreEditor or nil
)

-- Editor-side tools (project creation, package builds, Editor Bridge); Funke-Runtime stays on EditorRuntimeCommon.
Dependency.ToolingCommon = MergeDependencySets(
    {
        IncludeDirs = { "%{IncludeDir.FunkeTooling}" },
        DependsOn = { "Funke-Tooling" },
        Links = { "Funke-Tooling" }
    },
    Dependency.EditorRuntimeCommon
)

-- Picks the EnTT entity/version bit-split from the active project's
-- project.json. Default is 20 — matches EnTT's stock split, so
-- existing projects pay no extra memory and behave identically to the
-- unpatched engine. Cached so repeated calls from each consumer's
-- premake5.lua don't re-parse the file. The vendored EnTT header at
-- External/entt/src/entt/entity/entity.hpp branches on the resulting
-- -DFUNKE_ENTITY_BITS=N to adjust entt_traits<uint32_t>::entity_mask /
-- version_mask.
--
-- Mirrors the FunkeProject::Load validator in
-- Funke-Engine/src/Project/FunkeProject.cpp so the premake-time and
-- runtime views of the setting stay in sync.
FunkeEntityBits = nil
function GetFunkeEntityBits()
    if FunkeEntityBits ~= nil then
        return FunkeEntityBits
    end

    local default = 20
    local projectRootDir = _OPTIONS["funke-project"]
    if not projectRootDir or projectRootDir == "" then
        FunkeEntityBits = default
        return FunkeEntityBits
    end

    local manifestPath = path.join(projectRootDir, "project.json")
    if not os.isfile(manifestPath) then
        FunkeEntityBits = default
        return FunkeEntityBits
    end

    local file = io.open(manifestPath, "rb")
    if not file then
        FunkeEntityBits = default
        return FunkeEntityBits
    end
    local jsonText = file:read("*all")
    file:close()
    if not jsonText then
        FunkeEntityBits = default
        return FunkeEntityBits
    end

    jsonText = jsonText:gsub("//[^\n]*", ""):gsub("/%*.-%*/", "")
    local valueText = jsonText:match('"entityBits"%s*:%s*(%-?%d+)')
    if not valueText then
        FunkeEntityBits = default
        return FunkeEntityBits
    end

    local bits = tonumber(valueText)
    if bits == 16 or bits == 20 or bits == 22 or bits == 24 or bits == 28 then
        FunkeEntityBits = bits
    else
        print("[Funke] project.json: entityBits=" .. tostring(valueText)
            .. " is not one of {16, 20, 22, 24, 28}; falling back to 20.")
        FunkeEntityBits = default
    end
    return FunkeEntityBits
end

-- Writes the generated header that the EnTT patch reads to override
-- FUNKE_ENTITY_BITS at compile time. The build-time -D in
-- GetFunkeModuleDefines() (and in package-loader.lua's RegisterNative-
-- Project) is the fallback; the header tracks the source build's
-- configured entity-bit width. Prebuilt packages keep their compiled value.
--
-- Layout:
--   Funke-Engine/src/Generated/FunkeEntityBitsConfig.h
--
-- Every C++ project that compiles entt-using code has this folder on its
-- include path (the four main projects + RegisterNativeProject). On
-- premake regen we always rewrite the header so its value tracks
-- project.json. If the file ever drifts from the -D, the header
-- wins (it #undef/#defines FUNKE_ENTITY_BITS).
FunkeEntityBitsConfigHeader = path.join(ROOT_DIR,
    "Funke-Engine/src/Generated/FunkeEntityBitsConfig.h")
FunkeEntityBitsConfigIncludeDir = path.join(ROOT_DIR,
    "Funke-Engine/src/Generated")

function WriteFunkeEntityBitsConfigHeader()
    local bits = GetFunkeEntityBits()
    os.mkdir(FunkeEntityBitsConfigIncludeDir)
    local newContent =
        "// Auto-generated by premake. Do not edit by hand.\n" ..
        "// Overrides build-time -DFUNKE_ENTITY_BITS with the source build's\n" ..
        "// configured EnTT entity/version bit split.\n" ..
        "// See premake5.lua's WriteFunkeEntityBitsConfigHeader().\n" ..
        "#pragma once\n" ..
        "#undef  FUNKE_ENTITY_BITS\n" ..
        "#define FUNKE_ENTITY_BITS " .. tostring(bits) .. "\n"
    -- Skip the write when the on-disk content already matches. Touching the
    -- mtime here invalidates every TU that transitively includes entt (the
    -- header sits on every entt-using project's include path), which is what
    -- forces Visual Studio to recompile the world on every launcher-driven
    -- premake regen.
    local existing = io.open(FunkeEntityBitsConfigHeader, "rb")
    if existing then
        local current = existing:read("*all")
        existing:close()
        if current == newContent then return end
    end
    local file, err = io.open(FunkeEntityBitsConfigHeader, "wb")
    if not file then
        error("[Funke] cannot write " .. FunkeEntityBitsConfigHeader
            .. " (" .. tostring(err) .. ")")
    end
    file:write(newContent)
    file:close()
end

-- Run once at premake-time so the header exists before any project block
-- is processed.
WriteFunkeEntityBitsConfigHeader()

-- Reproduce the engine-owned changes in pinned upstream submodules.
-- Hash and path verification prevents dependency bumps from accepting stale patches.
require("premake/vendor-patches")
ApplyFunkeVendorPatches()

function GetFunkeModuleDefines()
    local hasApplication = FunkeModules.Render
        and FunkeModules.Audio
        and FunkeModules.Scripting
        and FunkeModules.Editor

    local defines =
    {
        "FUNKE_WITH_RENDER=" .. (FunkeModules.Render and "1" or "0"),
        "FUNKE_WITH_AUDIO=" .. (FunkeModules.Audio and "1" or "0"),
        "FUNKE_WITH_PHYSICS=" .. (FunkeModules.Physics and "1" or "0"),
        "FUNKE_WITH_SCRIPTING=" .. (FunkeModules.Scripting and "1" or "0"),
        -- FUNKE_WITH_EDITOR is intentionally NOT emitted here: it varies per
        -- build configuration (1 in Debug/Release so the workspace can host the
        -- editor, 0 in Dist so shipped runtimes carry no editor systems). It is
        -- applied by ApplyFunkeEditorModuleDefine() below, which every engine
        -- consumer calls right after defines(GetFunkeModuleDefines()).
        "FUNKE_WITH_APPLICATION=" .. (hasApplication and "1" or "0"),
        "FUNKE_WITH_2D=" .. (FunkeModules.TwoD and "1" or "0"),
        "FUNKE_WITH_3D=" .. (FunkeModules.ThreeD and "1" or "0"),
        "FUNKE_WITH_PHYSICS2D=" .. (FunkeModules.Physics2D and "1" or "0"),
        "FUNKE_WITH_PHYSICS3D=" .. (FunkeModules.Physics3D and "1" or "0"),
        "FUNKE_WITH_CSHARP=" .. (FunkeModules.CSharp and "1" or "0"),
        "FUNKE_WITH_BOLT=" .. (FunkeModules.Bolt and "1" or "0"),
        "FUNKE_WITH_TEXTSHAPING=" .. (FunkeModules.TextShaping and "1" or "0"),
        "FUNKE_ENTITY_BITS=" .. tostring(GetFunkeEntityBits()),
        -- Shrink magic_enum's default reflection window [-128, 127] -> [-1, 64].
        -- All engine-side reflected enums are small `enum class : uint8_t`
        -- with sequential values in [0, ~16] (see Funke-Engine/src/Components/
        -- and Funke-Engine/src/Graphics/Wrap.hpp for the only customized
        -- range). The default window instantiates 256 template specializations
        -- per reflected enum; ComponentInspectors.cpp reflects so many enums
        -- via Properties::MakeWith<T>() that even 64-bit cl.exe runs out of
        -- heap (C1060 in magic_enum.hpp). Shrinking the window cuts template
        -- bloat ~4x. If a new enum exceeds [-1, 64], specialize
        -- magic_enum::customize::enum_range<T> in its header (see
        -- Funke-Engine/src/Graphics/Wrap.hpp for the existing pattern).
        "MAGIC_ENUM_RANGE_MIN=-1",
        "MAGIC_ENUM_RANGE_MAX=32"
    }

    if FunkeModules.FullCompatibility then
        table.insert(defines, "FUNKE_ALL_MODULES=1")
    end

    return defines
end

-- Emits FUNKE_WITH_EDITOR per build configuration. MUST be called inside a
-- project block, right after defines(GetFunkeModuleDefines()).
--
-- Editor-support code in the engine (the PrefabTemplateCache .prefab watcher,
-- ProjectManager's cache hook, ...) is gated on `#if FUNKE_WITH_EDITOR`. It
-- compiles into Debug/Release so the dev workspace can host the editor, but is
-- stripped from Dist so a shipped runtime carries no editor-only systems.
-- When the workspace was generated without the editor module at all, it stays
-- off in every configuration.
--
-- Splitting it out per-config (rather than baking one value at premake time)
-- is safe for cross-DLL ODR: every binary in a single process is built in the
-- same configuration, so engine.dll and its consumers always agree on the
-- value (PrefabTemplateCache has an FUNKE_WITH_EDITOR-conditional member).
function ApplyFunkeEditorModuleDefine()
    if FunkeModules.Editor then
        filter "configurations:Dist"
            defines { "FUNKE_WITH_EDITOR=0" }
        filter "configurations:not Dist"
            defines { "FUNKE_WITH_EDITOR=1" }
        filter {}
    else
        defines { "FUNKE_WITH_EDITOR=0" }
    end
end

function UseFunkeEngineModuleDependencies()
    UseDependencySet(Dependency.EngineSelectedModules)
    UseFunkeProfilerDependencies(true)
end

-- Shared postbuild command: copy FunkeAssets into each target output
-- directory. The single source tree is `Funke-Runtime/FunkeAssets/`,
-- staged via one {COPYDIR} next to the consumer exe.
CopyFunkeAssets = '{COPYDIR} "' .. path.join(ROOT_DIR, "Funke-Runtime/FunkeAssets") .. '" "%{cfg.targetdir}/FunkeAssets"'
if os.host() ~= "windows" then
    -- {COPYDIR} is a plain `cp -r` here, which nests the folder inside an existing one from the second build on.
    CopyFunkeAssets = 'mkdir -p "%{cfg.targetdir}/FunkeAssets" && cp -rf "' .. path.join(ROOT_DIR, "Funke-Runtime/FunkeAssets") .. '/." "%{cfg.targetdir}/FunkeAssets"'
end

local function SharedLibFileName(projectName)
    if os.target() == "windows" then
        return projectName .. ".dll"
    elseif os.target() == "macosx" then
        return "lib" .. projectName .. ".dylib"
    end

    return "lib" .. projectName .. ".so"
end

-- Copies a shared library next to a consumer. On Linux / macOS a changed library is replaced by a new file
-- (rm + cp) instead of being overwritten in place: a running editor may have the old one mapped, and
-- truncating a mapped library crashes it (the editor rebuilds the runtime with make while it runs).
function CopySharedLibFile(source, destination)
    if os.target() == "windows" then
        return '{COPYFILE} "' .. source .. '" "' .. destination .. '"'
    end
    return 'cmp -s "' .. source .. '" "' .. destination .. '" || { rm -f "' .. destination ..
        '" && cp "' .. source .. '" "' .. destination .. '"; }'
end

local function CopySharedLib(projectName)
    local fileName = SharedLibFileName(projectName)
    return CopySharedLibFile(path.join(ROOT_DIR, "bin/" .. outputdir, projectName, fileName),
        "%{cfg.targetdir}/" .. fileName)
end

local function RemoveSharedLib(projectName)
    local target = "%{cfg.targetdir}/" .. SharedLibFileName(projectName)
    if os.target() == "windows" then
        return 'if exist "' .. target .. '" del /F /Q "' .. target .. '"'
    end
    return 'rm -f "' .. target .. '"'
end

-- Shared postbuild command: copy the engine SharedLib next to each consumer executable
-- so it resolves at runtime without depending on PATH.
local function DawnSharedLibFileName()
    if os.target() == "macosx" then
        return "libwebgpu_dawn.dylib"
    end

    return "libwebgpu_dawn.so"
end

CopyFunkeEngineDll = CopySharedLib("Funke-Engine")
CopyLauncherUI = CopySharedLib("Pkg.Funke.UI.Native")
CopyDawnSharedLib = ""
CopyNetHostSharedLib = ""
if os.target() == "macosx" then
    CopyNetHostSharedLib = CopySharedLibFile(path.join(ROOT_DIR, "External/dotnet/lib/libnethost.dylib"),
        "%{cfg.targetdir}/libnethost.dylib")
end
if FunkeModules.Render and os.target() ~= "windows" then
    local dawnSharedLib = DawnSharedLibFileName()
    CopyDawnSharedLib = CopySharedLibFile(path.join(ROOT_DIR, "External/dawn/build/src/dawn/native", dawnSharedLib),
        "%{cfg.targetdir}/" .. dawnSharedLib)
end

-- The Funke-GameComponents sidecar DLL is removed — user components now
-- register at runtime via DynamicComponentRegistrar in Funke-ScriptCore.
-- No per-project codegen artifact gets shipped alongside consumer exes.
CopyFunkeGameComponentsDll = "" -- retained as a no-op so any leftover postbuild reference stays harmless

-- Consumers load private ScriptCore copies so its shared build output remains replaceable while they run.
local function CopyScriptCoreArtifact(filename)
    return '{COPYFILE} "' ..
        path.join(ROOT_DIR, "bin/" .. (FunkeVariantRoot and outputdirFull or outputdir), "Funke-ScriptCore", filename) ..
        '" "%{cfg.targetdir}/' .. filename .. '"'
end

CopyScriptCoreArtifacts = {
    CopyScriptCoreArtifact("Funke-ScriptCore.dll"),
    CopyScriptCoreArtifact("Funke-ScriptCore.runtimeconfig.json"),
    CopyScriptCoreArtifact("Funke-ScriptCore.deps.json"),
}

-- Editor-only in-process hot-reload compiler (Funke-ScriptCompiler, a dotnet-built project outside the
-- solution). Optional: without it the editor falls back to dotnet build.
if os.target() == "windows" then
    local scriptCompilerDir = path.translate(path.join(ROOT_DIR, "bin/" .. outputdir, "Funke-ScriptCompiler"), "\\")
    CopyScriptCompilerArtifacts = { 'if exist "' .. scriptCompilerDir .. '\\Funke-ScriptCompiler.dll" xcopy /Y /Q /I "' ..
        scriptCompilerDir .. '\\Funke-ScriptCompiler.*" "%{cfg.targetdir}\\ScriptCompiler\\" >nul' }
else
    -- Funke-Managed (below) always builds it on Linux / macOS.
    local scriptCompilerDir = path.join(ROOT_DIR, "bin/" .. outputdir, "Funke-ScriptCompiler")
    CopyScriptCompilerArtifacts = { '{MKDIR} "%{cfg.targetdir}/ScriptCompiler"' }
    for _, file in ipairs({ "Funke-ScriptCompiler.dll", "Funke-ScriptCompiler.deps.json", "Funke-ScriptCompiler.runtimeconfig.json" }) do
        table.insert(CopyScriptCompilerArtifacts,
            '{COPYFILE} "' .. path.join(scriptCompilerDir, file) .. '" "%{cfg.targetdir}/ScriptCompiler/' .. file .. '"')
    end
end

-- Materialize a self-contained EngineSDK/ folder next to the Launcher exe
-- so the zipped Launcher can build new projects' NativeScripts (which
-- generate a CMakeLists.txt that hard-references ${FUNKE_DIR}/Funke-Engine/
-- src and ${FUNKE_DIR}/External/... — see BuildNativeScriptCMakeLists in
-- Funke-Engine/src/Project/FunkeProject.cpp). ResolveEngineRoot() picks up
-- the bundled SDK ahead of the dev-layout fallbacks. The script is a thin
-- batch wrapper around robocopy so the lua stays free of per-folder copy
-- spam; see scripts/CopyEngineSdk.bat for the actual copy list.
if os.target() == "windows" then
    CopyEngineSdk = 'call "' .. path.join(ROOT_DIR, "scripts/CopyEngineSdk.bat") ..
        '" "%{cfg.targetdir}/EngineSDK" "' .. ROOT_DIR ..
        '" "' .. path.join(ROOT_DIR, "bin/" .. outputdir) .. '"'
else
    CopyEngineSdk = FunkePython() .. ' "' .. path.join(ROOT_DIR, "scripts/CopyEngineSdk.py") ..
        '" "%{cfg.targetdir}/EngineSDK" "' .. ROOT_DIR ..
        '" "' .. path.join(ROOT_DIR, "bin/" .. outputdir) .. '"'
end

-- Managed projects consumers depend on: the solution's C# projects on Windows, the Funke-Managed
-- utility (scripts/BuildManaged.py) on Linux / macOS where gmake2 cannot build SDK-style projects.
function FunkeManagedDependencies(windowsProjects)
    if os.target() == "windows" then
        return windowsProjects
    end
    return { "Funke-Managed" }
end

-- SDL3 is a shared library so engine.dll and the consumer executables share one copy
-- of its global state. Each consumer ships it alongside its binary.
CopySDL3SharedLib = CopySharedLibFile(path.join(ROOT_DIR, SDL3Layout.SharedLibPath),
    "%{cfg.targetdir}/" .. SDL3Layout.SharedLibFileName)

-- Tracy is process-wide and ships only beside profiler-enabled development binaries.
if FunkeProfiler and FunkeProfiler.Enabled then
    CopyTracyDll = CopySharedLib("Tracy")
else
    CopyTracyDll = ""
end
RemoveTracyDll = RemoveSharedLib("Tracy")

function ApplyFunkeProfilerRuntime()
    if FunkeProfiler and FunkeProfiler.Enabled then
        filter "configurations:not Dist"
            postbuildcommands { CopyTracyDll }
        filter "configurations:Dist"
            postbuildcommands { RemoveTracyDll }
    else
        postbuildcommands { RemoveTracyDll }
    end
    filter {}
end

local function NormalizeRootPath(pathValue)
    if path.isabsolute(pathValue) then
        return pathValue
    end

    return path.join(ROOT_DIR, pathValue)
end

local function NormalizeRootPaths(paths)
    local normalized = {}

    for _, pathValue in ipairs(paths) do
        table.insert(normalized, NormalizeRootPath(pathValue))
    end

    return normalized
end

-- Apply per-config libdirs pointing at Dawn's Debug vs Release output
-- folders. Call once inside a project block; the filter context resets
-- afterwards so subsequent project config isn't accidentally scoped.
--
-- `rootRelPrefix` is the path prefix to prepend so the (repo-root-
-- relative) Dawn build directory resolves correctly from the consumer's
-- own premake working directory. Top-level project folders (Funke-Engine/,
-- Funke-UIEditor/, etc.) need "../"; deeper folders (Tests/Funke-Engine-
-- Tests/) need "../../" — caller picks.
--
-- Why per-config: webgpu_dawn.lib lives in both `Debug/` and `Release/`
-- subdirectories with /MDd vs /MD runtime selection respectively. Linking
-- the wrong-config lib into an /MDd Debug engine produces LNK2038
-- "RuntimeLibrary" + "_ITERATOR_DEBUG_LEVEL" mismatch errors.
--
-- Dist is what games ship. On Windows it links the Vulkan-free Dawn from
-- External/dawn/build-lean (D3D12 + D3D11 + Null; scripts/dawn/SetupDawn.bat),
-- ~1 MB less engine code in Dist; Debug/Release keep Vulkan so the editor can test it.
-- Without that build Dist falls back to the full Dawn.
FunkeDawnLeanDist = os.target() == "windows"
    and os.isfile(path.join(ROOT_DIR, "External/dawn/build-lean/src/dawn/native/Release/webgpu_dawn.lib"))

function ApplyDawnLibDirs(rootRelPrefix)
    local p = rootRelPrefix or "../"
    filter "configurations:Debug"
        libdirs { p .. "External/dawn/build/src/dawn/native/Debug" }
    filter "configurations:Release"
        libdirs { p .. "External/dawn/build/src/dawn/native/Release" }
    filter "configurations:Dist"
        libdirs { p .. (FunkeDawnLeanDist and "External/dawn/build-lean" or "External/dawn/build") .. "/src/dawn/native/Release" }
        if FunkeDawnLeanDist then defines { "FNK_DAWN_NO_VULKAN" } end
    filter {}
    -- Single-config generators (Make / Ninja — i.e. the Linux + macOS builds,
    -- and CI) emit the lib straight into .../native/ with no per-config
    -- subfolder, so the per-config dirs above never match there. Add the bare
    -- path for every config as a fallback. On Windows (multi-config VS) the
    -- bare .../native/ holds no webgpu_dawn lib — the libs live in the Debug/
    -- and Release/ subfolders above — so this is a harmless search-path miss
    -- with no LNK2038 risk. On Linux a Debug engine linking the Release .a is
    -- fine: libstdc++ has no _ITERATOR_DEBUG_LEVEL ABI split, unlike MSVC's
    -- /MDd vs /MD. This is what lets CI build Release Dawn once and link it
    -- into both the Release and Debug engine builds.
    libdirs { p .. "External/dawn/build/src/dawn/native" }
end

-- True when an engine-shipped package with this name is installed on disk —
-- its manifest is present at <repo>/packages/<Name>/funke-package.lua. The
-- package loader (premake/package-loader.lua) registers exactly those, so this
-- is a faithful "will the Pkg.<Name> project exist in the workspace?" predicate.
-- It checks the filesystem rather than loader state, so a consumer's premake5.lua
-- can call it even though packages are loaded last. Lets a sample opt into a
-- package link only when the package is actually present, so a checkout without
-- it (CI, a fresh clone, a user who hasn't fetched it from the registry) builds
-- clean instead of emitting MSB3245 for an unresolvable assembly reference.
function FunkeEnginePackageInstalled(name)
    return os.isfile(path.join(ROOT_DIR, "packages", name, "funke-package.lua"))
end

function UseDependencySet(dep)
    if dep.IncludeDirs then
        includedirs(NormalizeRootPaths(dep.IncludeDirs))
    end

    if dep.LibDirs then
        libdirs(NormalizeRootPaths(dep.LibDirs))
    end

    if dep.DependsOn then
        dependson(dep.DependsOn)
    end

    if dep.Links then
        links(dep.Links)
    end

    if dep.Defines then
        defines(dep.Defines)
    end
end

-- Variant for intermediate StaticLib projects whose consumer .exe handles
-- the linking. Skips LibDirs and Links because MSVC's lib.exe MERGES input
-- .lib files into the output archive (it doesn't just record references).
-- Routing Links onto a StaticLib's <Lib><AdditionalDependencies> bloats the
-- resulting .lib by the combined size of every transitively-listed static
-- lib — e.g. webgpu_dawn.lib is ~185 MB Release / ~1.36 GB Debug, and ends
-- up archived wholesale inside the consuming StaticLib if links() is called.
-- Headers, dependson() (build-order), and defines() are still applied so the
-- TUs in this lib see the same include paths / preprocessor surface as the
-- consumer .exes that link the actual dependencies.
function UseDependencySetNoLink(dep)
    if dep.IncludeDirs then
        includedirs(NormalizeRootPaths(dep.IncludeDirs))
    end

    if dep.DependsOn then
        dependson(dep.DependsOn)
    end

    if dep.Defines then
        defines(dep.Defines)
    end
end

function UseFunkeProfilerDependencies(linkTracy)
    if not (FunkeProfiler and FunkeProfiler.Enabled) then
        return
    end

    filter "configurations:not Dist"
        if linkTracy then
            UseDependencySet(Dependency.Profiler)
        else
            UseDependencySetNoLink(Dependency.Profiler)
        end
    filter {}
end

group "Dependencies"
if FunkeModules.Render then
    project "ImGui"
        location (FunkeProjectLocation("ImGui", path.join(ROOT_DIR, "premake/generated/ImGui")))
        kind "StaticLib"
        language "C++"
        cppdialect "C++20"
        staticruntime "off"

    targetdir (path.join(ROOT_DIR, "bin/" .. outputdir .. "/%{prj.name}"))
    objdir (path.join(ROOT_DIR, "bin-int/" .. outputdir .. "/%{prj.name}"))

    files
        {
            -- Core
            "External/imgui/imconfig.h",
            "External/imgui/imgui.h",
            "External/imgui/imgui_internal.h",
            "External/imgui/imstb_rectpack.h",
            "External/imgui/imstb_textedit.h",
            "External/imgui/imstb_truetype.h",
            "External/imgui/imgui.cpp",
            "External/imgui/imgui_draw.cpp",
            "External/imgui/imgui_tables.cpp",
            "External/imgui/imgui_widgets.cpp",

            -- Backends:
            --   * imgui_impl_sdl3 — used by editor / launcher / runtime
            --     executables for input + window-event plumbing.
            --   * imgui_impl_wgpu — used by engine.dll via
            --     Gui/ImGuiImplWebGPU.cpp for in-engine ImGui draws on the
            --     shared wgpu::Device. Headers are reachable through
            --     Dependency.ImGui below (DawnLayout spliced in).
            "External/imgui/backends/imgui_impl_sdl3.h",
            "External/imgui/backends/imgui_impl_sdl3.cpp",
            "External/imgui/backends/imgui_impl_wgpu.h",
            "External/imgui/backends/imgui_impl_wgpu.cpp"
        }

        if _OPTIONS["with-imgui-demo"] then
            files { "External/imgui/imgui_demo.cpp" }
        end

        vpaths
        {
            ["Core/*"] =
            {
                "External/imgui/imconfig.h",
                "External/imgui/imgui.h",
                "External/imgui/imgui_internal.h",
                "External/imgui/imstb_rectpack.h",
                "External/imgui/imstb_textedit.h",
                "External/imgui/imstb_truetype.h",
                "External/imgui/imgui.cpp",
                "External/imgui/imgui_draw.cpp",
                "External/imgui/imgui_tables.cpp",
                "External/imgui/imgui_widgets.cpp"
            },
            ["Backends/*"] =
            {
                "External/imgui/backends/imgui_impl_sdl3.h",
                "External/imgui/backends/imgui_impl_sdl3.cpp",
                "External/imgui/backends/imgui_impl_wgpu.h",
                "External/imgui/backends/imgui_impl_wgpu.cpp"
            },
            ["Optional/*"] = { "External/imgui/imgui_demo.cpp" }
        }

        UseDependencySet(Dependency.ImGui)

        -- The WebGPU backend's surface helper uses Cocoa / CAMetalLayer on macOS.
        filter { "system:macosx", "files:**/imgui_impl_wgpu.cpp" }
            compileas "Objective-C++"

        filter "system:windows"
            -- See Funke-Engine/premake5.lua for the rationale on
            -- MultiProcessorCompile + /Zc:preprocessor.
            FunkeMultiProcessorCompile()
            buildoptions { "/FS", "/Zc:preprocessor" }
            systemversion "latest"

        filter "configurations:Debug"
            runtime "Debug"
            symbols "On"
            defines { "_DEBUG" }

        filter "configurations:Release"
            runtime "Release"
            optimize "On"
            symbols "On"
            defines { "NDEBUG" }

        filter "configurations:Dist"
            runtime "Release"
            optimize "Full"
            symbols "Off"
            defines { "NDEBUG" }

        filter {}
end

-- md4c (Markdown parser) for the editors' Markdown preview and its tests.
if FunkeModules.Editor and not FunkeVariantRoot then
    project "MD4C"
        location (path.join(ROOT_DIR, "External/md4c"))
        kind "StaticLib"
        language "C"
        cdialect "C99"
        staticruntime "off"

        targetdir (path.join(ROOT_DIR, "bin/" .. outputdir .. "/%{prj.name}"))
        objdir (path.join(ROOT_DIR, "bin-int/" .. outputdir .. "/%{prj.name}"))

        files { "External/md4c/md4c.c", "External/md4c/md4c.h" }

        filter "configurations:Debug"
            runtime "Debug"
            symbols "On"

        filter "configurations:Release or Dist"
            runtime "Release"
            optimize "On"

        filter {}
end

-- Dawn (WebGPU) and SDL3 are built out-of-band by scripts/dawn/SetupDawn.* and
-- scripts/sdl/SetupSDL.py; premake only links them (see dawn.lua / sdl3.lua).

if FunkeModules.Render then
    include "premake/dependencies/sheenbidi.lua"
end
if FunkeModules.Physics2D then
    include "premake/dependencies/box2d.lua"
end
if FunkeModules.Physics3D then
    include "premake/dependencies/jolt.lua"
end

if FunkeProfiler.Enabled then
    include "premake/dependencies/tracy.lua"
end

include "Funke-Engine"

-- The solution builds the managed projects on Windows. gmake2 cannot build SDK-style .NET 10 projects,
-- so Linux / macOS run them through dotnet in one utility project the native consumers depend on.
-- A runtime variant reuses the full build's ScriptCore: the C# surface is module-independent.
if FunkeVariantRoot then
    -- nothing managed
elseif os.target() == "windows" and not FunkeCoreValidationRoot then
    include "Funke-PackageTool"
    if FunkeModules.Scripting then
        include "Funke-ScriptCore"
        include "Funke-Sandbox"
    end
elseif not FunkeCoreValidationRoot and FunkeModules.Scripting then
    group "Core"
    project "Funke-Managed"
        location "premake/generated/Funke-Managed"
        -- "Makefile", not "Utility": gmake2 never runs a Utility project's commands.
        kind "Makefile"
        targetdir ("bin/" .. outputdir .. "/%{prj.name}")
        objdir ("bin-int/" .. outputdir .. "/%{prj.name}")
        buildcommands {
            FunkePython() .. ' "' .. path.join(ROOT_DIR, "scripts/BuildManaged.py") .. '" --configuration %{cfg.buildcfg}'
                .. ' --output-dir "' .. path.join(ROOT_DIR, "bin/" .. outputdir) .. '"'
                .. ' --intermediate-dir "' .. path.join(ROOT_DIR, "bin-int/" .. outputdir) .. '"'
        }
    group ""
end

-- Shared StaticLib between the editor and launcher; must be defined
-- before either consumer is `include`d so each project's DependencySet
-- resolution can see it.
if FunkeModules.Editor or FunkeModules.FullCompatibility then
    include "Funke-EditorRuntime"
    if not FunkeVariantRoot then
        include "Funke-Tooling"
    end
end

if FunkeModules.Editor and not FunkeVariantRoot then
    -- `funke` command-line tool; compiles Funke-EditorCore's build sources directly.
    include "Funke-CLI"
    -- The editor, drawn with the Funke.UI package (links its native layer, so it needs the package projects).
    if not FunkeIsolatedRoot then
        include "Funke-UIEditor"
    end
end

if FunkeModules.FullCompatibility then
    if not FunkeVariantRoot then
        include "Funke-Launcher"
    end
    include "Funke-Runtime"
end

group ""

-- Tests live in their own group so they're easy to spot in the IDE solution
-- explorer and trivial to disable by commenting out this block.
if not FunkeIsolatedRoot then
    group "Tests"
        include "Tests/Funke-Engine-Tests"
        include "Tests/Funke-Editor-Tests"
    group ""
end

if _OPTIONS["module-validation"] and not FunkeCoreValidationRoot then
    group "Tests"
        include "Tests/Funke-Module-Tests"
    group ""
end

-- Load any funke-package.lua manifests under packages/ and register their projects.
if not FunkeIsolatedRoot then
    local FunkePackageLoader = dofile(path.join(ROOT_DIR, "premake/package-loader.lua"))
    FunkePackageLoader.LoadAll()

    -- The launcher ships the engine workspace's UI library as a desktop host dependency.
    if os.target() == "windows" and FunkeModules.FullCompatibility and FunkeEnginePackageInstalled("Funke.UI") then
        project "Pkg.Funke.UI.Native"
            files { path.join(ROOT_DIR, "Funke-Launcher/LauncherUI.rc") }
            filter "configurations:Release or Dist"
                buildoptions { "/guard:cf" }
                linkoptions { "/DYNAMICBASE", "/NXCOMPAT", "/HIGHENTROPYVA", "/guard:cf" }
            filter {}
    end
end
