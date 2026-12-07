using Funke.Interop;

namespace Funke;

/// <summary>Controls for the 3D renderer that are not per-component settings.</summary>
public static class Renderer3D
{
    /// <summary>
    /// Prepares <paramref name="root"/> and its descendants for their first visible frame: uploads the meshes, textures
    /// and material data of every MeshRenderer and SkinnedMeshRenderer and compiles their shaders and color/shadow
    /// pipelines. Disabled entities are included, so a hidden enemy prefab can be warmed on a loading or title screen
    /// and spawn mid-match without a hitch. Nothing is drawn. The work runs synchronously during the scene's next
    /// rendered frames, so spread large sets over several frames. Returns the number of renderers queued (0 when the
    /// entity has none or the 3D module is off).
    /// </summary>
    public static int Prewarm(Entity? root) => root is null || root.ID == 0 ? 0 : InternalCalls.Renderer3D_Prewarm(root.ID);

    /// <summary>
    /// <see cref="Prewarm(Entity?)"/> for every MeshRenderer and SkinnedMeshRenderer of a loaded scene, e.g. right after
    /// an additive load behind a loading screen. When the work is done, the log reports how many pipelines and shader
    /// programs it created and how long it took, and names any shader that did not compile and draws as the magenta fallback.
    /// Returns the number of renderers queued (0 when the scene is not loaded or has none).
    /// </summary>
    public static int Prewarm(Scene? scene) => scene is null || !scene.IsLoaded ? 0 : InternalCalls.Renderer3D_PrewarmScene(scene.Name);
}
