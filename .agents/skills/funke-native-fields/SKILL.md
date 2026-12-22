---
name: funke-native-fields
description: "Expose data of Funke native C++ scripts in the Inspector: automatic public fields, supported types, FNK_NATIVE_OVERRIDES and FNK_NATIVE_FIELDS descriptors, entity, component, script and asset pickers, lists and dictionaries, and keeping saved values across renames. Use when a native script needs tunable values or references, or when a C++ field does not show up or loses its saved value."
---

# Inspector fields in native scripts

## Automatic fields

Public data members of supported types are discovered at build time and shown in the Inspector. Private members, functions and static data are not. `const` members are read-only.

```cpp
#include <Funke/Scripting.hpp>
#include <map>
#include <string>
#include <vector>

using namespace Funke;

struct Movement { float Gain = 2.5f; int Steps = 3; };
struct Slot { int Rank = 1; std::string Label; };

class Mover : public NativeScript {
    int DebugLevel = 0;                              // private: hidden unless added below
public:
    bool Enabled = true;
    float Speed = 4.0f;
    Movement Config;                                 // nested struct, shown as a group
    std::vector<Slot> Slots;                         // rows of plain structs
    std::vector<std::vector<int>> Levels;            // nested list
    std::map<std::string, float> Weights;            // string-keyed dictionary
    int Transient = 0;

    Entity Target = Entity::Null;                    // entity picker
    ComponentRef<Transform2DComponent> Location;     // picker filtered by component

    FNK_NATIVE_OVERRIDES(
        NativeFields::Make<&Mover::Speed>("Speed", "Movement speed")
            .WithHeader("Movement").WithSpace(6).WithClamp(0, 100)
            .WithTooltip("Units per second").EnabledIf("Enabled"),
        FNK_NATIVE_FIELD(Mover, DebugLevel).AsReadOnly(),
        NativeFields::Hide("Transient"))
};
REGISTER_SCRIPT(Mover)
```

## Supported types

| Kind | Types |
|---|---|
| Scalars | `bool`, integer types, `float`, `double`, `std::string`, enums |
| Math | GLM float and integer vectors, `Funke::Color` |
| Structs | plain aggregates of the above; nested fields use dotted keys such as `Config.Gain` |
| Lists | `std::vector<T>` of scalars or of plain structs with scalar fields |
| Nested | `std::vector<std::vector<T>>`, `std::map<std::string, T>`, `std::unordered_map<std::string, T>` with scalar values |
| References | `Entity`, `ComponentRef<T>` for an engine component or a registered C++ script |

Struct rows show their columns in alphabetical order. Changing a row struct's fields requires migrating the saved rows.

## Adjusting fields

`FNK_NATIVE_OVERRIDES(...)` in the public section changes the automatic list:

- `NativeFields::Make<&Class::Member>("Key", "Label")` with `.WithHeader`, `.WithSpace`, `.WithClamp(min, max)`, `.WithTooltip`, `.EnabledIf("OtherKey")`, `.AsReadOnly()`.
- `FNK_NATIVE_FIELD(Class, Member)` adds a member (also a private one) under its own name.
- `NativeFields::Hide("Key")` removes a public member from the Inspector.

`FNK_NATIVE_FIELDS(...)` instead defines the whole list by hand and turns automatic discovery off for that class.

## Asset and reference pickers

Asset references are stored in a `std::string` member and bound to a picker:

```cpp
std::string Icon;
std::string Prefab;

FNK_NATIVE_OVERRIDES(
    NativeFields::Reference<&Card::Icon, PropertyType::TextureRef>("Icon"),
    NativeFields::Reference<&Card::Prefab, PropertyType::PrefabRef>("Prefab"))
```

Picker types: `EntityRef`, `PrefabRef`, `TextureRef`, `AudioRef`, `FontRef`, `SceneRef`, `AssetRef`. The string keeps the serialized reference, including a prefab or texture-slice qualifier. `PropertyType::Graph` on a string member gives the curve editor. A string-backed component picker: `NativeFields::Component<&Mover::Target>("Target", "cpp:OtherScript")`.

## Rules

- **The key is what is saved.** With automatic fields the key is the member name, so renaming a member drops its saved values. Add an explicit descriptor that keeps the old key when renaming.
- Saved values are applied before `OnAwake`.
- Check a `ComponentRef` or `Entity` field before use; the target may be missing.
- `ComponentRef<T>` members used as runtime caches (set in `Start`) must not be listed as fields.
- A reload in Edit mode restores registered field values and nothing else; state in Play mode needs `CaptureReloadState`/`RestoreReloadState` (`funke-native-scripting`).
- Fields that come only from macros or third-party headers may need explicit descriptors.
- Set the CMake option `FUNKE_NATIVE_AUTO_FIELDS=OFF` for a project that wants only explicit declarations.

## Editing from the command line

`funke editor apply` sets native script fields in Edit mode with `property.set` on component `script:ClassName`. Lists are JSON arrays, struct rows are objects, nested lists are arrays of arrays, and dictionaries are arrays of `[key, value]` pairs. A malformed row or a duplicate key rejects the edit (`funke-cli-editor-bridge`).

VS Code snippets for descriptors are generated into the project (`fnkfields`, `fnkfield`, `fnkscript`, `fnkref`).

Reference: `Github-Docs/Documentation/Scripting/Scripting.md` (Inspector fields in C++, C++ editor templates).
