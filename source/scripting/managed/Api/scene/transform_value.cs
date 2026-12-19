using System;
using System.Runtime.InteropServices;

namespace deren {
    /// <summary>Local pose relative to the parent. Only the three vector fields cross the native ABI.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct transform_value {
        public vector_3 position;
        public vector_3 rotation_degrees;
        public vector_3 scale;

        public static transform_value identity => new() { scale = vector_3.one };

        public quaternion rotation {
            readonly get => quaternion.euler(rotation_degrees);
            set => rotation_degrees = value.euler_degrees;
        }

        public readonly vector_3 forward => rotation * vector_3.forward;
        public readonly vector_3 right => rotation * vector_3.right;
        public readonly vector_3 up => rotation * vector_3.up;

        /// <summary>Local matrix in the project's row-vector convention: scale * rotation * translation.</summary>
        public readonly matrix_4x4 matrix => matrix_4x4.trs(position, rotation, scale);

        public readonly vector_3 transform_point(vector_3 point) => position + rotation * (scale * point);

        /// <summary>Transforms a parent-space point to local space. Zero scale is not invertible.</summary>
        public readonly vector_3 inverse_transform_point(vector_3 point) {
            if (scale.x == 0 || scale.y == 0 || scale.z == 0) {
                throw new InvalidOperationException("Cannot invert a transform with a zero scale component.");
            }
            return (quaternion.inverse(rotation) * (point - position)) / scale;
        }

        /// <summary>Directions use rotation alone, preserving length even under nonuniform scale.</summary>
        public readonly vector_3 transform_direction(vector_3 direction) => rotation * direction;
        public readonly vector_3 inverse_transform_direction(vector_3 direction) => quaternion.inverse(rotation) * direction;
    }
}
