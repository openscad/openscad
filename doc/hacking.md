# Coding Style

The OpenSCAD coding style is encoded in `.clang-format`.

Coding style highlights:

* Use 2 spaces for indentation
* Use C++11 functionality where applicable. Please read Scott Meyer's Effective Modern C++ for a good primer on modern C++ style and features: https://shop.oreilly.com/product/0636920033707.do

## Beautifying code

Code to be committed can be beautified by running `./scripts/beautify.sh`. This will, by default,
beautify all files that are currently changed compared to `origin/master`.

Alternatively, it's possible to beautify the entire codebase by running `./scripts/beautify.sh --all`.

All pull requests must pass `./scripts/beautify.sh --check`. In rare cases beautify may need to be run multiple times before all issues are resolved.

### Matching the CI `clang-format` version locally

The pinned `clang-format` version is defined in `scripts/beautify.sh` (`CLANG_FORMAT_VERSION`, currently `22.1.8`) and used by both GitHub Actions CI and local runs.

To run the **exact same `clang-format` version as CI** on **macOS, Linux, or Windows/MSYS2**, install [`uv`](https://docs.astral.sh/uv/) (recommended) or `pipx`:

* **macOS:** `brew install uv`
* **Linux:** `curl -LsSf https://astral.sh/uv/install.sh | sh` (or via your distro package manager)
* **Windows / MSYS2:** `pacboy -S uv:p` (in MSYS2) or `winget install astral-sh.uv`

When `uv` (or `pipx`) is in `PATH`, `./scripts/beautify.sh` automatically downloads and caches the exact pinned `clang-format` PyPI wheel and uses it (no manual `clang-format` installation or version juggling needed). If neither `uv` nor `pipx` is installed, `./scripts/beautify.sh` falls back to a local `clang-format-22` / `clang-format` (printing a warning if the version differs). You can also force a specific executable via `CLANG_FORMAT=/path/to/clang-format ./scripts/beautify.sh`.

To deal with any remaining environment differences, the CI workflow also generates a patch on failure. This can be downloaded from GitHub after a job fails, or generated locally using `act` and `docker`:

    act -j Beautify -P ubuntu-24.04=ghcr.io/catthehacker/ubuntu:act-24.04 --artifact-server-path build/artifacts/
    unzip build/artifacts/1/beautify-patch/beautify-patch.zip
    git apply beautify.patch

This can be done automatically using `./scripts/hard_beautify.sh`, which also functions as a git hook.

## pre-commit

OpenSCAD supports [pre-commit](https://pre-commit.com) which runs
clang-format and a few other tools on code you want to commit.

It is available in all major Linux distributions or can be installed
via `pip install pre-commit`.

Immediately after cloning the repository, run `pre-commit install`
once, to install the necessary git hook.

From then on, every time you commit changes, pre-commit will execute
some hooks which will complain if there are issues for example with
the code-styling. Minor things will be fixed automatically, but the
commit will still be aborted. You should review those automated fixes
and address any additional findings.  Stage those changes and commit
again.

If you want to run the hooks without committing, you can run
`pre-commit run`. It will only check the staged versions of files
though.

# Regression Tests

See `testing.md`

# How to add new function/module

* Implement
* Add test
* Modules: Add example
* Document:
   * wikibooks
   * cheatsheet
   * Modules: tooltips (Editor.cc)
   * External editor modes
   * Add to RELEASE_NOTES.md
