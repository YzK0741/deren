# C++ pruning plan after editor removal

Branch `feature/animation-breaking-change` · 2026-12-13 · Batches 1 and 2 implemented

Start with the IME diagnostics and unused GLFW wrappers. Keep gameplay, input delivery, and the managed ABI stable. Leave the dialog decision independent so it cannot block the C# API work.

## Execution record · 2026-12-13

- Batch 1 removed IME probes, diagnostics and the unused composition tracking flag. Live commit, preedit, candidate positioning and procedure chaining remain. The shared conversion helpers now live in `source/app/ime_text.hpp`.
- Batch 2 removed the three unused GLFW query wrappers, the forwarding setter and its always-true flag. The hidden-window test drives the installed GLFW handlers directly to check UI capture, drag continuation, release, scroll and focus loss.
- Batch 3 deferred. Keep the picker, configuration sentinel and platform dependencies together pending a public API decision.
- All eight native module IDs have managed consumers. See `Interop/tables/{scene,ui,audio,rml_ui,collision}_api.cs` for IDs 1, 2, 3, 4/6 and 9, `Api/scene/scene_tree.cs` for ID 5 and `runtime/asset_catalog.cs` for ID 11. ABI 47 is unchanged. This check establishes module reachability only.
- Windows targeted tests passed at baseline (29), after batch 1 (30) and after batch 2 (31). The arena passed project checks and captured 48 frames in all three runs. The fresh Windows demo export also passed validation and captured 48 frames. The final arena capture differs slightly from baseline in the character region.
- No physical keyboard IME session or interactive gameplay pass was performed. Native input method behavior, focus transitions on a live desktop, and out-of-tree C++ consumers remain unverified. The full unrelated Vulkan test fixture build was outside these targeted runs.

## Baseline and evidence

The current launch path is `deren.exe → scripts_base.dll → scripts_assemble.dll`. The last targeted run passed 28 managed host, RmlUi, and configuration tests. The arena passed project validation and a 48-frame capture. Repeat the checks below before editing. The earlier full build stopped in `source/tests/generate_vulkan_query_fixture.py` during source extraction. Record its current status separately.

- Save a scoped pre-change diff and copies of affected untracked files. Preserve unrelated edits in the working tree. Keep each batch independently reversible.
- For each symbol, record its declaration, definitions, address-taking sites, callers, build conditions, exported surface, and tests. Check module imports, generated bindings, callback tables, and tools. A name search alone cannot establish that an exported function is safe to remove.
- The findings below cover in-repository consumers. Both app modules export their classes. If a supported external consumer depends on a candidate, retain that method and its dependencies. Record the decision in the batch review.

## Batch 1 · Retire editor input diagnostics

| Location | Evidence | Proposed change |
| --- | --- | --- |
| `source/app/glfw.cppm` | `dispatch_ime_probe` only sends synthetic start/end messages. No caller found. | Remove the helper and its comment. |
| `source/app/window_ime.cppm` and `window_ime.cpp` | No callers found for `probe_composition` or `probe_text_mapping`. The only call to `utf16_from_utf8` is in the composition probe. | Preserve a CPU test for surrogate pairs and caret offsets before deleting the probes and probe-only conversion. Keep `utf8_from_utf16` and live composition handling. |
| Same IME files | `report()` exposes diagnostic counters with no reader found. | Remove `ime_report`, the getter, storage and bookkeeping. Preserve calls with side effects, especially `ImmSetCandidateWindow`. Keep the candidate count used to emit events. |

Preserve the Win32 subclass chain, installation and teardown, the non-Windows branch, and the IME commit path through `run.cpp` to `actions.type_character`. Defer `set_caret_rect` and caret positioning. A missing caller does not exclude use of default coordinates.

**Acceptance** — Verify real text commits once, composition cancellation adds no text, focus loss and closing the window work, and candidate handling still works. Run the CPU mapping test and the shared checks below. Record any interactive checks that could not be run.

## Batch 2 · Simplify GLFW input forwarding

In `source/app/glfw.cppm`, the repository search found only definitions for `left_mouse_button_down`, `cursor_position`, `should_close` and `set_camera_forwarding`. Remove the first three after checking exported consumers. The app loop uses `runtime.poll_events(true)` and `ends_session`. Cursor events use a separate GLFW callback.

Treat camera forwarding as a separate change. The flag starts true and the unused setter is its only observed writer. If the setter can go, fold the flag out of the cursor, drag, button and scroll paths. Preserve event publication order, consumption checks, release delivery, focus loss, drag continuation and previous callbacks. Retain window controls called through `window_control.cs → scene_api.cs → app_scripting.cpp → run.cpp`.

**Acceptance** — Exercise camera drag across UI, wheel over UI and scene, release outside the window, focus loss, Escape and native close. Confirm gameplay receives no duplicate pointer events and RmlUi consumes the same actions as before.

## Batch 3 · Decide separately on the model picker

**Default decision — retain for this pass.** No application caller of `ask_open_file` was found. The exported utility, configuration contract and link dependencies have different owners.

1. Trace `utility.cppm → utility.cpp → platform_functions.hpp → platform_dialog.cpp` and check tools and platform consumers. The `wants_model_dialog` test verifies recognition of the exact string `ask`. It does not demonstrate a working startup dialog.
2. If the picker API is retired, remove its wrapper, platform implementation, declarations and CMake source entry together. Review `source/utility/utility.cmake`, root `CMakeLists.txt`, and the comment in `source/app/app.cmake`. Drop explicit `comdlg32` linkage only after checking other consumers and comparing actual imports against the backend boundary baseline. Preserve unrelated platform functions.
3. Keep `model_ask`, `wants_model_dialog`, `config_ask_model.toml` and the parser tests unless a separate migration defines how existing projects should handle the sentinel. Preserve ordinary paths and case-sensitive near misses. Never silently reinterpret the sentinel as a filename.

**Acceptance** — Rebuild utility consumers, run configuration and utility tests, and verify platform builds and import changes. Defer deletion if supported consumers remain unresolved.

## Native binding audit before C# expansion

Freeze ABI 47 for these batches. Keep IDs, table sizes, slot order, calling conventions and startup layout unchanged. Trace each candidate in both directions between `source/scripting/managed_host.cppm`, `source/app/app_scripting.cpp`, `source/scripting/managed/Interop/tables/`, public C# APIs, runtime code and test hosts.

| Keep | Reachability to verify |
| --- | --- |
| Scene 1, node bounds 5 | Script node operations, transforms, animation, camera and window callbacks |
| UI 2, RmlUi 4 and 6 | Game UI, optional module negotiation and missing-module tests |
| Audio 3, collision 9 | Scene audio, character movement and collision callbacks |
| Asset catalog 11 | Read-only project validation before a scene exists |

Keep unassigned IDs 7, 8 and 10 unused. Preserve the separate test game entry, host lifecycle, bundled .NET resolution and script callbacks. Defer ABI removals, source-file splits, renderer changes and third-party deletion. Track future API needs as existing native capability, C# wrapper needed, or new native capability needed.

## Shared verification and rollback

From the repository root with the configured Windows toolchain, use the same build configuration and assets before and after each batch. The arena path below is the existing local validation project.

```powershell
cmake --build build --target deren test_managed_host test_app_config test_rml_document test_rml_scripting test_utility test_ime_text test_glfw_input -j 6
ctest --test-dir build --output-on-failure -R 'managed|rml|app_config|^test_utility$|^test_ime_text$|^test_glfw_input$'
$arena = (Resolve-Path build/arena-merged).Path
$exe = (Resolve-Path build/deren.exe).Path
Start-Process -FilePath $exe -ArgumentList @('run', $arena, '--check-project') -WorkingDirectory $arena -WindowStyle Hidden -Wait -PassThru
Start-Process -FilePath $exe -ArgumentList @('run', $arena, '--capture-frames', '48') -WorkingDirectory $arena -WindowStyle Hidden -Wait -PassThru
```

Require zero exit codes, the expected test set, three attached arena behaviours and a new 1600×900 screenshot. Compare the same frame and check movement, camera, animation transitions and contact effects interactively. A startup capture alone cannot validate input. Repeat the packaged demo smoke test from a fresh export for the final candidate.

Record changed symbols, retained exceptions, test counts and failures, and any binary import changes. If a regression appears, restore only that batch's hunks from its snapshot and repeat the failing check. Begin C# API expansion once batches 1 and 2 pass and all deferred items have a recorded disposition.

