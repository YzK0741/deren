using System;

namespace deren {
    /// <summary>Exposes a public writable behaviour field for scene parameter binding.</summary>
    [AttributeUsage(AttributeTargets.Field, Inherited = true)]
    public sealed class script_field : Attribute {
        public script_field(string? label = null) {
            this.label = label;
        }

        public string? label { get; }
    }

    /// <summary>An asset-library ID assigned to a behaviour by the scene.</summary>
    public readonly record struct asset_reference(string id);
}
