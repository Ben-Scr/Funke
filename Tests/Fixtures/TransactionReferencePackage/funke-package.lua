-- Reference package for the editor transaction restore contract (EDT-035).
-- Funke-Editor-Tests links its native layer as a static package; see PackageRestoreContractTests.cpp.
return {
    name        = "Funke.TransactionReference",
    version     = "1.0.0",
    description = "Test fixture: a package component that opts into editor transactions and binds to a package-owned resource.",
    engine      = ">=2026.1.0",
    layers = {
        native = {
            sources = { "src/**.cpp", "include/**.hpp" },
            includes = { "include" },
        },
    },
    dependencies = {},
}
