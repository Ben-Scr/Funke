using Funke;

namespace ScriptingExamples;

/// <summary>
/// Minimal first-person-style walker for an entity with a Character Controller 3D: WASD walks relative to the
/// entity's yaw, Q/E turn, Space jumps. Input is read every frame; the controller applies it in the fixed step.
/// </summary>
public class PlayerController3D : EntityScript
{
    public float WalkSpeed = 4.0f;
    public float RunSpeed = 7.0f;
    public float JumpSpeed = 5.0f;
    public float TurnSpeed = 120.0f;

    public override void OnUpdate()
    {
        if (GetComponent<CharacterController3D>() is not { } controller || Transform3D is not { } transform)
            return;

        float turn = (Input.GetKey(KeyCode.E) ? 1.0f : 0.0f) - (Input.GetKey(KeyCode.Q) ? 1.0f : 0.0f);
        if (turn != 0.0f)
        {
            Vector3 rotation = transform.Rotation;
            transform.Rotation = new Vector3(rotation.X, rotation.Y - turn * TurnSpeed * Time.DeltaTime, rotation.Z);
        }

        float forward = (Input.GetKey(KeyCode.W) ? 1.0f : 0.0f) - (Input.GetKey(KeyCode.S) ? 1.0f : 0.0f);
        float strafe = (Input.GetKey(KeyCode.D) ? 1.0f : 0.0f) - (Input.GetKey(KeyCode.A) ? 1.0f : 0.0f);
        Vector3 direction = transform.Forward * forward + transform.Right * strafe;
        direction = new Vector3(direction.X, 0.0f, direction.Z);
        if (direction.LengthSquared() > 1.0f) direction = direction.Normalized();

        float speed = Input.GetKey(KeyCode.LeftShift) ? RunSpeed : WalkSpeed;
        // Move persists until changed, so a zero vector is what stops the character.
        controller.Move(direction * speed);

        if (Input.GetKeyDown(KeyCode.Space))
            controller.Jump(JumpSpeed);
    }
}
