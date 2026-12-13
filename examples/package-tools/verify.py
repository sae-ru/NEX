"""Exercise the two optional POSIX adapters without installing dependencies."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--nex", type=Path, required=True)
    parser.add_argument("--python", type=Path, required=True, help="Interpreter with Markdown 3.10.2")
    parser.add_argument("--node", type=Path, required=True)
    parser.add_argument("--node-modules", type=Path, required=True, help="Directory containing PostCSS 8.5.30")
    args = parser.parse_args()
    if os.name != "posix":
        parser.error("these example launchers use POSIX shebangs")
    nex = args.nex.resolve(strict=True)
    here = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="nex-package-tools-") as folder:
        root = Path(folder).resolve()
        env = os.environ.copy()
        (root / "node_modules").symlink_to(args.node_modules.resolve(strict=True), target_is_directory=True)
        for tool, executable, file, flags in (
            ("POSTCSS", args.node, "selectors.cjs", ""),
            ("MARKDOWN", args.python, "render_markdown.py", " -I"),
        ):
            interpreter = str(executable.absolute())
            if any(c.isspace() for c in interpreter):
                parser.error("use interpreter paths without whitespace")
            script = root / file
            script.write_bytes(f"#!{interpreter}{flags}\n".encode() + (here / file).read_bytes())
            script.chmod(0o700)
            env["NEX_PROCESS_TOOL_" + tool] = str(script)
        shutil.copyfile(here / "checks.nex", root / "checks.nex")
        (root / "nex.json").write_text(json.dumps({"schema": "nex.project/1", "entry": "checks.nex",
                                                   "language": "0.30"}), encoding="utf8")
        subprocess.run([nex, "dep", "add", "nex_json_tool@0.1.0", "--registry", here.parents[1] / "registry"],
                       cwd=root, env=env, timeout=30, check=True)
        subprocess.run([nex, "test"], cwd=root, env=env, timeout=180, check=True)


if __name__ == "__main__":
    main()
