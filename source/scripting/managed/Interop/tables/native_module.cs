namespace deren.scripting {
    internal enum native_module : uint {
        scene = 1,
        ui = 2,
        audio = 3,
        rml_ui = 4,
        node_bounds = 5,
        rml_ui_extended = 6,
        /// <summary>ABI 45: the capsule collision world (see <c>collision_api</c>).</summary>
        collision = 9,
        asset_catalog = 11,
        /// <summary>Optional render settings and feature-lane controls (see <c>render_settings_api</c>).</summary>
        render_settings = 12,
        /// <summary>Optional spatial hierarchy and world matrix queries (see <c>node_transform_api</c>).</summary>
        node_transform = 13,
    }
}
