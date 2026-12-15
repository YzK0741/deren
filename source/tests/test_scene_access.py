"""Run the scene access integration probe against a built Deren executable and the sample block."""
import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from xml.sax.saxutils import escape


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    args = parser.parse_args()
    exe = args.executable.resolve()
    root = Path(__file__).resolve().parents[2]
    assembly = exe.parent / "source/runtime/scripts_base.dll"
    with tempfile.TemporaryDirectory(prefix="scene-access-") as folder:
        game = Path(folder)
        # Exercise native matrix decomposition with a known noncommuting rotation.
        assets = game / "asset"
        shutil.copytree(root / "asset/block", assets / "block")
        model = assets / "block/block.gltf"
        data = json.loads(model.read_text(encoding="utf-8"))
        data["nodes"][0]["rotation"] = [0.2, 0.4, 0.4, 0.8]
        model.write_text(json.dumps(data), encoding="utf-8")
        subprocess.run([sys.executable, str(root / "scripts/tools/new_game_project.py"), folder,
                        "--assembly", str(assembly), "--asset-library", str(assets)], check=True)
        for name, second in (("main", "False"), ("next", "True")):
            (game / f"scenes/{name}.scene.toml").write_text(
                f'[document]\nversion = 11\nname = "{name}"\n\n[[node]]\n'
                'uid = "9cda627c-cfb6-4748-89ad-e8127d917460"\nname = "Probe"\n'
                'script = "scripts_assemble.dll:scene_tests.scene_access_probe"\n'
                f'script_parameter."second" = "{second}"\n', encoding="utf-8")
        project = game / "scripts_assemble.csproj"
        project.write_text(
            '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
            '</PropertyGroup><ItemGroup><Reference Include="scripts_base">'
            f'<HintPath>{escape(assembly.as_posix())}</HintPath><Private>false</Private>'
            '</Reference></ItemGroup></Project>', encoding="utf-8")
        (game / "probe.cs").write_bytes(Path(__file__).with_name("scene_access_probe.cs").read_bytes())
        subprocess.run(["dotnet", "build", str(project), "-c", "Release", "-o", str(game / "scripts")], check=True)
        result = subprocess.run([str(exe), "run", folder, "--capture-frames", "10"], cwd=game,
                                capture_output=True, timeout=90)
        if result.returncode or not (game / "scene-access.ok").exists():
            log = game / "deren-debug.log"
            text = log.read_text(errors="replace") if log.exists() else result.stderr.decode(errors="replace")
            raise RuntimeError("\n".join(line for line in text.splitlines() if
                                         "Game" in line or "script" in line.lower() or "error" in line.lower())[-1800:])
        print("Scene access, native rotation readback, update clock and scene replacement passed.")


if __name__ == "__main__":
    main()
