#!/usr/bin/env python3

"""qt_sysver() in scripts/check-dependencies.sh must detect both Qt 5 and Qt 6.

It previously only ran `qtchooser -qt=5` and otherwise looked for Qt 5 headers,
so a Qt 6 install (or a non-qtchooser Qt) showed up as "unknown".
"""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SCRIPT = Path(__file__).resolve().parent.parent / "scripts" / "check-dependencies.sh"
FAKE_QMAKE_TOOLS = ("qmake6", "qmake-qt6", "qmake", "qmake-qt5", "qtchooser")


def write_fake_tool(bin_dir, name, body):
    tool = bin_dir / name
    tool.write_text("#!/bin/sh\n" + body + "\n", encoding="utf-8", newline="\n")
    tool.chmod(0o755)


def run_case(bash, functions, name, files, stubs, expected):
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        bin_dir = root / "bin"
        bin_dir.mkdir()
        for tool in FAKE_QMAKE_TOOLS:
            write_fake_tool(bin_dir, tool, "exit 1")
        for tool, body in stubs.items():
            write_fake_tool(bin_dir, tool, body)
        for relative, content in files.items():
            path = root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8", newline="\n")

        env = os.environ.copy()
        env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
        command = 'chmod +x "$3"/*; . "$1"; qt_sysver "$2"; printf "%s" "$qt_sysver_result"'
        result = subprocess.run(
            [bash, "-c", command, "_", functions.as_posix(), root.as_posix(), bin_dir.as_posix()],
            env=env,
            capture_output=True,
            text=True,
        )
        actual = result.stdout.strip()
        if result.returncode != 0 or actual != expected:
            detail = (result.stderr or "").strip()
            raise AssertionError(
                f"{name}: expected {expected!r}, got {actual!r}"
                + (f" ({detail})" if detail else "")
            )
        print(f"{name}: {actual}")


def main():
    bash = os.environ.get("BASH") or shutil.which("bash")
    if not bash:
        print("bash not found, skipping check-dependencies.sh tests")
        return 0

    text = SCRIPT.read_text(encoding="utf-8")
    if "\nmain()" not in text:
        raise AssertionError("could not isolate functions from check-dependencies.sh")
    with tempfile.TemporaryDirectory() as directory:
        functions = Path(directory) / "functions.sh"
        functions.write_text(text.split("\nmain()", 1)[0], encoding="utf-8", newline="\n")

        qmake6 = 'if [ "$1" = "-query" ] && [ "$2" = "QT_VERSION" ]; then echo "6.8.2"; exit 0; fi\nexit 1'
        qtchooser = 'if [ "$1" = "-run-tool=qmake" ]; then echo "Using Qt version 5.15.2 in /fake/qt"; exit 0; fi\nexit 1'
        # The original script rejected a failed qtchooser call with a non-zero status and
        # never tried qmake6; make the stub fail explicitly to cover that path.
        failing_qtchooser = "exit 1"

        cases = [
            (
                "qmake6 query",
                {
                    "qmake6": qmake6,
                    "qtchooser": failing_qtchooser,
                },
                {},
                "6.8.2",
            ),
            (
                "Qt 6 header fallback",
                {},
                {
                    "include/x86_64-linux-gnu/qt6/QtCore/qconfig.h":
                        '#define QT_VERSION_STR "6.8.2"\n',
                },
                "6.8.2",
            ),
            (
                "Qt 5 header fallback",
                {},
                {
                    "include/qt5/QtCore/qglobal.h":
                        '#define QT_VERSION_STR "5.15.8"\n',
                },
                "5.15.8",
            ),
            (
                "qtchooser Qt 5",
                {"qtchooser": qtchooser},
                {},
                "5.15.2",
            ),
        ]

        for name, stubs, files, expected in cases:
            run_case(bash, functions, name, files, stubs, expected)
    return 0


if __name__ == "__main__":
    sys.exit(main())
