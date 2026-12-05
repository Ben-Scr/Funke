return {
    name = "Fokus.Android",
    version = "1.0.0",
    description = "Local focus-timer notifications and screen-awake control; no network or tracking.",
    layers = {
        csharp = {
            sources = { "Source/**.cs" },
        },
    },
    android = {
        java = { "Android/Java/**.java" },
        manifest = "Android/AndroidManifest.xml",
    },
}
