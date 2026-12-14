using System.Numerics;

namespace deren.runtime;

internal static class scene_math {
    internal static Matrix4x4 local_matrix(transform_value value) =>
        Matrix4x4.CreateScale(vector(value.scale)) * rotation(value.rotation_degrees) *
        Matrix4x4.CreateTranslation(vector(value.position));

    internal static Matrix4x4 rotation(vector_3 value) =>
        Matrix4x4.CreateRotationZ(value.z * mathf.deg_to_rad) * Matrix4x4.CreateRotationX(value.x * mathf.deg_to_rad) *
        Matrix4x4.CreateRotationY(value.y * mathf.deg_to_rad);

    internal static Vector3 vector(vector_3 value) => value.native;

    internal static vector_3 vector(Vector3 value) => vector_3.from(value);
}
