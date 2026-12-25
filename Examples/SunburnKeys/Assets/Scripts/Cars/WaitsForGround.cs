using Funke;

/// <summary>Holds a thing of the whole town still, and hides it, while the piece of town below it is not loaded.</summary>
public class WaitsForGround : EntityScript
{
    public Rigidbody3D? Body;
    public Entity? Visual;
    private bool? m_Here;
    public override void OnUpdate()
    {
        if (Body == null || Transform3D == null || TownLoader.Current is not { } town) return;
        bool here = town.Covers(Transform3D.Position); if (here == m_Here) return;
        m_Here = here; Body.BodyType = here ? BodyType.Dynamic : BodyType.Static; if (Visual != null) Visual.IsEnabled = here;
    }
}
