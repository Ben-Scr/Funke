-- SheenBidi (Unicode Bidirectional Algorithm, Apache-2.0) for text layout. Built from its unity source; its
-- Source/ folder (Core/, Text/, ...) stays on this project's include path only, so it can't shadow engine headers.
project "SheenBidi"
    location (FunkeProjectLocation("SheenBidi", path.join(ROOT_DIR, "premake/generated/SheenBidi")))
    kind "StaticLib"
    language "C"
    cdialect "C11"
    staticruntime "off"
    warnings "Off"

    targetdir (path.join(ROOT_DIR, "bin/" .. outputdir .. "/%{prj.name}"))
    objdir (path.join(ROOT_DIR, "bin-int/" .. outputdir .. "/%{prj.name}"))

    files
    {
        path.join(ROOT_DIR, "External/SheenBidi/Source/SheenBidi.c")
    }

    includedirs
    {
        path.join(ROOT_DIR, "External/SheenBidi/Headers"),
        path.join(ROOT_DIR, "External/SheenBidi/Source")
    }

    defines { "SB_CONFIG_UNITY" }

    filter "system:windows"
        buildoptions { "/FS" }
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
