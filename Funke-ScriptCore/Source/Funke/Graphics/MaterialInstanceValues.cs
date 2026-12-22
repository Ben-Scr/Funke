using System;
using Funke.Interop;

namespace Funke;

/// <summary>
/// One renderer's own values for the shader properties declared with <c>// @property instance</c>. Everything else, and
/// every property without a value here, comes from the shared <see cref="Material"/>, which these calls never change.
/// Renderers that share a mesh and a material still draw together. The values belong to the entity, last until it is
/// destroyed and are not saved. Names the shader does not declare as instance properties have no effect.
/// </summary>
public readonly struct MaterialInstanceValues
{
    private readonly ulong m_Entity;

    internal MaterialInstanceValues(ulong entity) => m_Entity = entity;

    public void SetFloat(string name, float value) => Set(name, new Vector4(value, 0, 0, 0));
    public void SetVector(string name, Vector2 value) => Set(name, new Vector4(value.X, value.Y, 0, 0));
    public void SetVector(string name, Vector3 value) => Set(name, new Vector4(value.X, value.Y, value.Z, 0));
    public void SetVector(string name, Vector4 value) => Set(name, value);
    public void SetColor(string name, Color value) => Set(name, value);

    /// <summary>False when this renderer uses the material's value.</summary>
    public bool TryGetFloat(string name, out float value)
    {
        bool found = TryGetVector(name, out Vector4 v);
        value = v.X;
        return found;
    }

    /// <summary>Components the property does not have are 0.</summary>
    public bool TryGetVector(string name, out Vector4 value)
        => InternalCalls.MaterialInstance_Get(m_Entity, Hash(name), out value);

    public bool TryGetColor(string name, out Color value)
    {
        bool found = TryGetVector(name, out Vector4 v);
        value = new Color(v.X, v.Y, v.Z, v.W);
        return found;
    }

    /// <summary>Goes back to the material's value.</summary>
    public void Reset(string name) => InternalCalls.MaterialInstance_Reset(m_Entity, Hash(name));
    /// <summary>Goes back to the material's value for every property.</summary>
    public void ResetAll() => InternalCalls.MaterialInstance_Reset(m_Entity, 0);

    private void Set(string name, Vector4 value)
    {
        if (!float.IsFinite(value.X) || !float.IsFinite(value.Y) || !float.IsFinite(value.Z) || !float.IsFinite(value.W))
            throw new ArgumentOutOfRangeException(nameof(value));
        InternalCalls.MaterialInstance_Set(m_Entity, Hash(name), value);
    }

    // HashShaderPropertyName in C++. Property names are ASCII, so a char is a byte.
    internal static ulong Hash(string name)
    {
        ArgumentException.ThrowIfNullOrEmpty(name);
        ulong hash = 14695981039346656037ul;
        foreach (char c in name) hash = unchecked((hash ^ (byte)c) * 1099511628211ul);
        return hash;
    }
}
