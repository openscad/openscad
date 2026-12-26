#!/usr/bin/env bash
set -euo pipefail
# Reformat C++ code using clang-format

# This script can be set directly as a git hook:
# cd .git/hooks/
# ln -s ../../scripts/beautify.sh pre-commit

# Resolve script's real location (follow symlinks)
SCRIPT_DIR="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"

# ROOT_DIR="$(git -C "$SCRIPT_DIR" rev-parse --show-toplevel)"
ROOT_DIR="$( cd "$SCRIPT_DIR/.." && pwd )"

# Pinned clang-format version used by both CI and local runs (via uv / pipx).
# Keep .pre-commit-config.yaml's mirrors-clang-format rev in sync when bumping.
CLANG_FORMAT_VERSION="22.1.8"
CLANG_FORMAT_MAJOR="${CLANG_FORMAT_VERSION%%.*}"

DOALL=0
CHECKALL=0
DOSTAGED=0
SHOWVERSION=0
DIFFBASE="origin/master"

function usage() {
    local script
    script=$(basename "$0")
    cat << EOF
Usage: $script [--all|--staged|--check|--diffbase=BASE|--version]

Runs clang-format (${CLANG_FORMAT_VERSION}) on files. Default scope is files changed from origin/master.

    --all               format all files
    --staged            format staged files
    --check             check files, do not make changes
    --diffbase=BASE     format files that differ from BASE
    --version           print resolved clang-format version and exit

Resolution order:
  1. \$CLANG_FORMAT environment variable (if set)
  2. Local clang-format if it already matches ${CLANG_FORMAT_VERSION}
  3. uv (uv tool run clang-format==${CLANG_FORMAT_VERSION})
  4. pipx (pipx run --spec clang-format==${CLANG_FORMAT_VERSION} clang-format)
  5. Local clang-format-${CLANG_FORMAT_MAJOR} or clang-format (with version-mismatch warning)
EOF
}

# Resolve clang-format command so macOS, Linux, Windows/MSYS2, and CI run the same version.
function resolve_clang_format() {
    CLANG_FORMAT_CMD=()
    if [ -n "${CLANG_FORMAT:-}" ]; then
        CLANG_FORMAT_CMD=("$CLANG_FORMAT")
    elif command -v clang-format >/dev/null 2>&1 && [[ "$(clang-format --version 2>/dev/null || true)" == *"version ${CLANG_FORMAT_VERSION}"* ]]; then
        CLANG_FORMAT_CMD=("clang-format")
    elif command -v uv >/dev/null 2>&1; then
        local -a uv_args=(tool run --quiet --no-build --from "clang-format==${CLANG_FORMAT_VERSION}")
        # Under MSYS2, avoid MinGW Python (incompatible with win_amd64 PyPI wheels)
        if [ -n "${MSYSTEM:-}" ]; then
            uv_args+=(--managed-python)
        fi
        CLANG_FORMAT_CMD=(uv "${uv_args[@]}" clang-format)
    elif command -v pipx >/dev/null 2>&1; then
        CLANG_FORMAT_CMD=(pipx run --quiet --spec "clang-format==${CLANG_FORMAT_VERSION}" clang-format)
    elif command -v "clang-format-${CLANG_FORMAT_MAJOR}" >/dev/null 2>&1; then
        CLANG_FORMAT_CMD=("clang-format-${CLANG_FORMAT_MAJOR}")
    elif command -v clang-format >/dev/null 2>&1; then
        CLANG_FORMAT_CMD=("clang-format")
    else
        echo "Error: neither 'uv', 'pipx', nor 'clang-format' was found in PATH." >&2
        echo "Install uv (https://docs.astral.sh/uv/) so $0 automatically runs clang-format ${CLANG_FORMAT_VERSION} on macOS, Linux, and Windows/MSYS2." >&2
        exit 1
    fi

    FORMAT_CMD=("${CLANG_FORMAT_CMD[@]}" -i --style=file)
    CHECK_CMD=("${FORMAT_CMD[@]}" --dry-run --Werror)
    VERSION_CMD=("${CLANG_FORMAT_CMD[@]}" --version)
}

# Filter out any files that shouldn't be auto-formatted.
function filter_and_add_files() {
    local raw_files="$1"
    local line
    while IFS= read -r line; do
        case "$line" in
            ""|*/ext/*|ext/*) continue ;;
            *.h|*.hpp|*.cc|*.cpp) FILES+=("$line") ;;
        esac
    done <<< "$raw_files"
}

function collect_all_files() {
    local raw_files
    raw_files=$(find src \( -name "*.h" -o -name "*.hpp" -o -name "*.cc" -o -name "*.cpp" \) -a -not -name findversion.h)
    filter_and_add_files "$raw_files"
}

# collect files that differ from DIFFBASE.
function collect_changed_files() {
    local ancestor raw_files
    ancestor=$(git merge-base HEAD "$DIFFBASE")
    raw_files=$(git --no-pager diff --name-only "$ancestor")
    filter_and_add_files "$raw_files"
}

function collect_staged_files() {
    local raw_files
    raw_files=$(git diff --name-only --cached)
    filter_and_add_files "$raw_files"
}

function run_clang_format() {
    local -a cmd
    if ((CHECK)); then
        cmd=("${CHECK_CMD[@]}")
    else
        cmd=("${FORMAT_CMD[@]}")
    fi

    if ((${#FILES[@]} == 0)); then
        if [ "$SCOPE" != "all" ]; then
            echo "No files to format, exiting..."
        fi
        return 0
    fi

    if [ "$SCOPE" != "all" ]; then
        echo "Reformatting files:"
        printf '%s\n' "${FILES[@]}"
    fi

    printf '%s\0' "${FILES[@]}" | xargs -0 "${cmd[@]}"
}

# parse options
for PARAM in "$@"; do
    case "$PARAM" in
        --diffbase=*)
            VALUE="${PARAM#*=}"
            [ -z "${VALUE}" ] && echo "script option --diffbase=BASE requires a non-empty value" && exit 1
            DIFFBASE="${VALUE}"
            ;;
        --diffbase)
            echo "script option --diffbase=BASE requires a non-empty value"
            exit 1
            ;;
        --check)
            CHECKALL=1
            ;;
        --all)
            DOALL=1
            ;;
        --staged)
            DOSTAGED=1
            ;;
        --version)
            SHOWVERSION=1
            ;;
        -h|--help)
            usage
            exit
            ;;
    esac
done

resolve_clang_format

if ((SHOWVERSION)); then
    "${VERSION_CMD[@]}"
    exit 0
fi

CHECK=0
if ((DOALL)); then
    SCOPE="all"
    MESSAGE="Reformatting all files..."
elif ((DOSTAGED)); then
    SCOPE="staged"
    MESSAGE="Reformatting staged files..."
elif ((CHECKALL)); then
    SCOPE="all"
    CHECK=1
    MESSAGE="Checking all files..."
else
    SCOPE="changed"
    MESSAGE="Reformatting files that differ from $DIFFBASE..."
fi

cd "$ROOT_DIR"

echo "$MESSAGE"
DETECTED_VERSION="$("${VERSION_CMD[@]}")"
echo "$DETECTED_VERSION"
if [[ "$DETECTED_VERSION" != *"version ${CLANG_FORMAT_VERSION}"* ]]; then
    echo "Warning: CI uses clang-format ${CLANG_FORMAT_VERSION}. Install uv (https://docs.astral.sh/uv/) to match CI automatically." >&2
fi

FILES=()
case "$SCOPE" in
    all)
        collect_all_files
        ;;
    staged)
        collect_staged_files
        ;;
    changed)
        collect_changed_files
        ;;
esac

run_clang_format
RETURN_VALUE=$?

printf 'Completed with %s\n' "$DETECTED_VERSION"
exit "$RETURN_VALUE"
