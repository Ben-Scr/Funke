"""Where each C# type is listed. Keys are type names or, for the rest of a source file, 'File:'-prefixed file names.
A type that no key covers stops the build, so new API cannot go missing from the site."""

CATEGORIES = [
    ("scripts", "Scripts and lifecycle", "The classes your code derives from, the callbacks they receive, waiting with coroutines, and the attributes that shape the Inspector.", [
        ("Script types", ["EntityScript", "GlobalSystem", "SceneSystem", "IHotReloadState", "ReloadState"]),
        ("Coroutines", ["File:Awaiters"]),
        ("Attributes", ["ShowInEditorAttribute", "HideFromEditorAttribute", "HeaderAttribute", "ToolTipAttribute", "SpaceAttribute",
            "ClampValueAttribute", "EnabledIfAttribute", "EditorReadOnlyAttribute", "EditorIgnoreAttribute", "CreateDataAssetAttribute",
            "ResetOnPlayAttribute", "DevCommandAttribute"]),
    ]),
    ("entities", "Entities and scenes", "Create, find and destroy entities, reach their components, move them, and load scenes.", [
        ("Entities and components", ["Entity", "EntityRef", "EntityOrigin", "Component", "ComponentHandle", "IComponent", "NameComponent", "EntityPicker"]),
        ("Transforms", ["Transform2D", "Transform3D", "TransformUtility", "Space"]),
        ("Scenes", ["Scene", "SceneManager", "LoadSceneMode", "PreloadedScene", "SceneLoadPhase", "SceneLoadProgress", "File:WorldOrigin"]),
    ]),
    ("input", "Input", "Keyboard, mouse, touch, gamepads and the cursor.", [
        ("Input", ["Input", "KeyCode", "MouseButton", "Touch", "TouchPhase", "GamepadButton", "GamepadAxis", "GamepadDevice", "File:Cursor"]),
    ]),
    ("physics", "Physics", "Bodies, colliders, joints, raycasts and collision layers. 2D runs on Box2D, 3D on Jolt.", [
        ("2D", ["Rigidbody2D", "BodyType", "RigidbodyConstraints2D", "Collider2D", "BoxCollider2D", "CircleCollider2D", "PolygonCollider2D",
            "Collision2D", "Physics2D", "RaycastHit2D", "Joint2D", "File:ComponentsPhysics2D"]),
        ("3D", ["Rigidbody3D", "ForceMode3D", "RigidbodyConstraints3D", "CharacterController3D", "Collider3D", "BoxCollider3D", "SphereCollider3D",
            "CapsuleCollider3D", "CapsuleDirection", "MeshCollider3D", "Collision3D", "Physics3D", "RaycastHit3D", "OverlapHit3D",
            "QueryFilter3D", "QueryResult3D", "Joint3D", "File:ComponentsPhysics3D"]),
        ("Layers", ["File:PhysicsLayer", "File:PhysicsLayers"]),
    ]),
    ("sprites", "2D rendering and text", "Sprites, text, 2D meshes and terrain.", [
        ("Sprites", ["SpriteRenderer", "Renderer2D"]),
        ("Text", ["TextRenderer", "TextAlignment", "TextVerticalAlignment", "TextWrapMode"]),
        ("Meshes and terrain", ["MeshRenderer2D", "Mesh2D", "TerrainRenderer2D", "TerrainFillMapping", "RuntimePoints2D"]),
    ]),
    ("rendering-3d", "3D rendering and lights", "Mesh renderers, lights, light probes and reflections.", [
        ("Meshes", ["MeshRenderer", "SkinnedMeshRenderer", "PrimitiveMesh", "Renderer3D"]),
        ("Lights", ["DirectionalLight", "PointLight", "SpotLight", "LightProbeVolume"]),
        ("Reflections", ["ReflectionProbe", "PlanarReflection"]),
    ]),
    ("cameras", "Cameras", "What the player sees: projection, following a target, and drawing a camera into a texture.", [
        ("Cameras", ["Camera2D", "Camera3D", "CameraProjection", "CameraBackground", "CameraUtility", "ScreenPointStatus"]),
        ("Following", ["CameraFollowRig", "File:CameraFollow"]),
        ("Camera output", ["File:CameraOutput", "File:CameraTexture"]),
    ]),
    ("materials", "Materials, meshes and shaders", "Textures, materials, meshes built in code, fonts and compute shaders.", [
        ("Materials and textures", ["Material", "MaterialSurface", "MaterialTransparency", "TransparentShadowMode", "MaterialInstanceValues",
            "Texture", "TextureFilter", "DefaultTexture", "RuntimeTextureLifetime", "TextureHandle", "Png"]),
        ("Meshes and fonts", ["Mesh", "Font"]),
        ("Compute", ["ComputeShader", "ComputeBuffer", "RenderTexture", "RenderTextureFormat"]),
    ]),
    ("effects", "Particles and screen effects", "Particle systems, post-processing, and the graphics settings behind an options menu.", [
        ("Particles", ["ParticleSystem2D", "ParticleSystem3D", "ParticleShape3D", "ParticleSpace3D", "ParticleBlendMode3D", "ParticleRenderMode3D",
            "ParticleCollision3D", "ParticleSimulation3D"]),
        ("Post-processing", ["File:PostProcessing2D"]),
        ("Graphics settings", ["RenderSettings", "GraphicsSettings", "GraphicsApplyStatus", "File:RenderSettings"]),
    ]),
    ("animation", "Animation", "Play clips, drive animator controllers and use root motion.", [
        ("Animator", ["Animator", "AnimationClip", "AnimatorController", "File:Animator"]),
    ]),
    ("audio", "Audio and video", "Sounds, mixing buses, streams, media keys and video.", [
        ("Audio", ["AudioSource", "Audio", "AudioOneShot", "AudioRolloff", "AudioBus", "AudioStream"]),
        ("Media", ["VideoPlayer", "MediaSession", "MediaCommand"]),
    ]),
    ("ui", "UI", "Canvas widgets, layout groups and pointer events.", [
        ("Widgets", ["Button", "Toggle", "Slider", "CircularSlider", "Dropdown", "InputField", "ScrollRect", "Scrollbar", "Image", "ImageType",
            "LocalizedText", "Mask", "Interactable"]),
        ("Layout", ["RectTransform", "RectTransformUtility", "HorizontalLayoutGroup", "VerticalLayoutGroup", "GridLayoutGroup", "ContentSizeFitter",
            "WidthConstraint"]),
        ("Events and options", ["UIPointer", "UITransitionMode", "File:UIEnums"]),
    ]),
    ("math", "Math and random", "Vectors, colours, curves, rays, noise and random numbers.", [
        ("Vectors and rotation", ["Vector2", "Vector3", "Vector4", "Vector2Int", "Vector3Int", "Vector4Int", "Quaternion"]),
        ("Values and curves", ["Mathf", "Color", "Graph", "CurveKey", "Range"]),
        ("Shapes and rays", ["AABB", "Bounds3D", "Ray", "Plane", "Aiming3D"]),
        ("Random and noise", ["Random", "RandomHandler", "ParallelRandom", "PerlinNoise2D"]),
        ("Text", ["File:TextUtility"]),
    ]),
    ("application", "Application and window", "Time, the running application, the engine and its window.", [
        ("Application", ["Time", "Application", "PermissionState", "Window", "File:Engine"]),
    ]),
    ("assets", "Assets, saves and localization", "Load assets, keep game data in Data Assets, save progress and translate text.", [
        ("Assets", ["AssetManager", "DataAsset"]),
        ("Saving", ["SaveData", "PlayerPrefs"]),
        ("Localization", ["Localization", "LanguageInfo"]),
    ]),
    ("devices", "Phone and desktop services", "Notifications, sharing, files, location, haptics and other services of the device.", [
        ("Files", ["File:FileDialog", "File:FilePicker", "File:FileDocuments", "File:FileDrop"]),
        ("Phone", ["SafeAreaInsets", "File:Haptics", "File:Notifications", "File:GeoLocation", "File:Biometrics", "File:TextToSpeech", "AndroidBridge"]),
        ("Sharing and web", ["Share", "File:DeepLinks", "WebView", "Network"]),
    ]),
    ("debugging", "Debugging and editor tools", "Logging, gizmos, performance numbers, console commands and your own editor windows.", [
        ("Debugging", ["Log", "LogInterpolatedStringHandler", "Gizmo", "DevConsole", "File:DebugStats", "PerformanceTimer"]),
        ("Editor", ["File:EditorWindow", "EditorGUI"]),
    ]),
    ("queries", "Queries and command buffers", "Walk over thousands of entities by component, and change the scene safely while doing it.", [
        ("Queries", ["QueryBuilder", "EntityQueryResult", "File:QueryRef", "File:QueryRefWithEntity", "Ref", "RefRO"]),
        ("Command buffers", ["EntityCommandBuffer", "EntityCommandBuffer.ParallelWriter", "EntityCommandBufferPlaybackMode"]),
    ]),
    ("jobs", "Jobs and atomics", "Spread work over the processor's cores.", [
        ("Jobs", ["IJob", "IJobFor", "IJobParallelFor", "JobHandle", "Job", "ParallelFor", "JobSystem", "JobSystemSpec", "JobContext", "JobRandom",
            "File:ParallelReducer"]),
        ("Entity jobs", ["File:IJobQuery", "ReadOnlyAttribute", "WriteOnlyAttribute"]),
        ("Atomics", ["File:AtomicInt", "File:AtomicLong", "File:AtomicFloat", "File:AtomicDouble", "File:AtomicBool", "File:AtomicRef"]),
    ]),
    ("native-collections", "Native collections", "Collections outside the garbage collector, usable from jobs.", [
        ("Collections", ["NativeArray", "NativeArray.ReadOnly", "NativeArray.WriteOnly", "NativeList", "NativeQueue", "NativeStack", "NativeDeque",
            "NativeHashset", "NativeDictionary", "NativePriorityQueue"]),
        ("Memory and values", ["NativeBuffer", "NativeMemoryPool", "NativeBitArray", "NativeString", "NativeBool"]),
    ]),
    ("native-components", "Native component views", "The engine's own component data as C# structs, for queries and jobs that must not allocate.", [
        ("Transforms and 2D", ["NativeTransform2D", "NativeTransform3D", "NativeSpriteRenderer", "NativeMeshRenderer2D", "NativeRectTransform",
            "NativeImage", "NativePhysicsLayer", "NativeAnimator"]),
        ("3D", ["File:NativeComponents3D"]),
    ]),
    ("ai", "Behavior trees", "A small behavior tree for enemies and other characters.", [
        ("Behavior trees", ["BehaviorTree", "BehaviorNode", "BehaviorResult"]),
    ]),
]


def bare(name):
    """'NativeArray<T>.ReadOnly' -> 'NativeArray.ReadOnly'."""
    out, depth = [], 0
    for char in name:
        if char == "<":
            depth += 1
        elif char == ">":
            depth -= 1
        elif not depth:
            out.append(char)
    return "".join(out)


def assign(types, locations):
    """[(id, title, summary, [(group, [ApiType])])]; every type is in exactly one group."""
    def source_file(entry):
        for name in (bare(entry.display).split(".")[-1], bare(entry.display).split(".")[0], bare(entry.name) + "1"):
            if name in locations:
                return locations[name][0].rsplit("/", 1)[1][:-3]
        return ""

    pages = [entry for entry in types.values() if not entry.is_enumerator]
    by_name = {bare(entry.display): entry for entry in pages}
    taken, result, unknown = set(), [], []
    names = {key for _, _, _, groups in CATEGORIES for _, keys in groups for key in keys if not key.startswith("File:")}
    for key in names:
        if key not in by_name:
            unknown.append(key)
    for identifier, title, summary, groups in CATEGORIES:
        filled = []
        for group, keys in groups:
            found = []
            for key in keys:
                if key.startswith("File:"):
                    matches = [e for e in pages if source_file(e) == key[5:] and bare(e.display) not in names]
                else:
                    matches = [by_name[key]] if key in by_name else []
                for entry in matches:
                    if entry.full not in taken:
                        taken.add(entry.full)
                        found.append(entry)
                        entry.category, entry.group = identifier, group
            filled.append((group, found))
        result.append((identifier, title, summary, filled))
    missing = [entry.full for entry in pages if entry.full not in taken]
    if missing or unknown:
        raise SystemExit("lib/categories.py: not listed: " + ", ".join(missing or ["-"]) + "; no such type: " + ", ".join(unknown or ["-"]))
    return result
