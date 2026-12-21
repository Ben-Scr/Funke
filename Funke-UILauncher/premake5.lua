-- Loaded in the canonical Funke-Launcher project.
local ui = path.join(ROOT_DIR, "Funke-UILauncher/src")
files { path.join(ui, "**.cpp"), path.join(ui, "**.hpp") }
includedirs {
    ui,
    path.join(ROOT_DIR, "Funke-UIEditor/src"),
    path.join(ROOT_DIR, "packages/Funke.UI/include")
}
local shared = path.join(ROOT_DIR, "Funke-Launcher/src/Systems")
files {
    path.join(shared, "LauncherController.*"),
    path.join(shared, "LauncherLibrary.cpp"),
    path.join(shared, "LauncherPreferences.cpp"),
    path.join(shared, "LauncherProjects.cpp"),
    path.join(shared, "LauncherTemplates.cpp"),
    path.join(shared, "LauncherLayerLaunch.cpp"),
    path.join(shared, "LauncherLayerProjectTasks.cpp"),
    path.join(shared, "LauncherSettings.cpp"),
    path.join(shared, "Prerequisites.cpp"),
    path.join(ROOT_DIR, "Funke-UIEditor/src/EditorIcons.cpp")
}
links { "Pkg.Funke.UI.Native" }
