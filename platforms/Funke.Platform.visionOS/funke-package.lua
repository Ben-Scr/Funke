return {
    name          = "Funke.Platform.visionOS",
    version       = "0.1.0",
    kind          = "platform",
    description   = "Experimental arm64 visionOS player for C++ games. Requires the iOS platform package.",
    platform      = "visionOS",
    builder       = "Builder/build.py",
    hosts         = "macos",
    nativeScripts = "1",
    protocol      = "1",
    dependencies  = { "Funke.Platform.iOS" },
}
