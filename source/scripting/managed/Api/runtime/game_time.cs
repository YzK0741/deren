namespace deren {
    /// <summary>Simulation time on the scene thread, shared by all behaviours across scene changes.</summary>
    public static class game_time {
        /// <summary>Seconds supplied to the current on_update callback.</summary>
        public static float delta_time { get; private set; }

        /// <summary>Sum of update steps, including the current one.</summary>
        public static double elapsed { get; private set; }

        /// <summary>One-based script update number, independent of presentation.</summary>
        public static ulong frame_count { get; private set; }

        internal static void reset() {
            delta_time = 0;
            elapsed = 0;
            frame_count = 0;
        }

        internal static void advance(float seconds) {
            delta_time = seconds;
            elapsed += seconds;
            ++frame_count;
        }
    }
}
