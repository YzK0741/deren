using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using deren.scripting;

namespace deren.runtime;

internal sealed unsafe class game_host : game_entry {
    private static scene_runtime? active;
    private string scene_path = string.Empty;
    private IReadOnlyDictionary<string, int> actions = new Dictionary<string, int>();
    private bool check;

    public script_status preinit(startup_options* options, int argc, byte** argv) {
        if (options == null || argc < 0 || (argc > 0 && argv == null)) { return script_status.invalid_argument; }
        string? scene = null;
        try {
            var args = new string[argc];
            for (int i = 0; i < argc; ++i) { args[i] = Marshal.PtrToStringUTF8((IntPtr)argv[i]) ?? ""; }
            for (int i = argc > 2 && args[1] == "run" ? 3 : 1; i < argc; ++i) {
                var parts = args[i].Split('=', 2);
                string value() => parts.Length == 2 ? parts[1] : ++i < argc ? args[i] : "";
                switch (parts[0]) {
                    case "--scene": scene = value(); break;
                    case "--capture-windowed": options->capture_windowed = 1; break;
                    case "--capture-frames":
                        if (!int.TryParse(value(), out int frames) || frames < 0) { return script_status.invalid_argument; }
                        options->capture_frames = frames;
                        break;
                    case "--check-project": check = true; options->check_project = 1; break;
                    default: return script_status.invalid_argument;
                }
            }
            string root = managed_bootstrap.project_directory;
            var manifest = toml_table.parse(File.ReadAllText(Path.Combine(root, "deren.toml")), out _);
            if (check) { return script_status.success; }
            scene ??= manifest?.table("game")?.text("scene");
            if (scene == null || !scene_runtime.try_resolve_scene(root, scene, out scene_path)) {
                host_logger.write("Game: expected a project-relative [game] scene.");
                return script_status.invalid_argument;
            }
            actions = scene_runtime.action_indices(manifest);
            return script_status.success;
        } catch (Exception error) {
            host_logger.write($"Game configuration: {error.Message}");
            return script_status.script_failure;
        }
    }

    public script_status initialize(native_api* api, managed_api* scripts) {
        if (api == null || scripts == null || active != null) { return script_status.invalid_argument; }
        var status = scene_api.initialize(api);
        if (status != script_status.success) { return status; }
        scripts->update = &update;
        scripts->stop = &stop;
        string root = managed_bootstrap.project_directory;
        if (check) {
            var report = project_validator.validate_project(root);
            foreach (var problem in report.problems) { host_logger.write($"Project check: {problem.describe()}"); }
            host_logger.write(report.summary());
            return report.ok ? script_status.success : script_status.script_failure;
        }
        game_time.reset();
        if (!scene_runtime.try_start(root, scene_path, actions, out active, out status)) { return status; }
        active!.apply_main_camera();
        return script_status.success;
    }

    [UnmanagedCallersOnly]
    private static script_status update(frame_info* frame) {
        try {
            return active == null ? script_status.success : active.update(frame);
        } catch (Exception error) {
            host_logger.write($"Game update: {error}");
            return script_status.script_failure;
        }
    }

    [UnmanagedCallersOnly]
    private static script_status stop() {
        try {
            active?.Dispose();
            return script_status.success;
        } catch (Exception error) {
            host_logger.write($"Game shutdown: {error}");
            return script_status.script_failure;
        } finally {
            active = null;
            game_time.reset();
        }
    }
}
