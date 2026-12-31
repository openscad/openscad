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

# Pinned clang-format version used by CI, pre-commit, and local runs (via uv / pipx).
CLANG_FORMAT_VERSION="22.1.8"
CLANG_FORMAT_MAJOR="${CLANG_FORMAT_VERSION%%.*}"

SCOPE=""
CHECK=0
SHOWVERSION=0
DIFFBASE="origin/master"

function usage() {
    local script
    script=$(basename "$0")
    cat << EOF
Usage: $script [--all|--staged|--diffbase=BASE] [--check]
       $script [--check] [--] FILE...
       $script --version

Runs clang-format (${CLANG_FORMAT_VERSION}) on C++ files in src/. Default scope is files changed from origin/master.

Scope options (mutually exclusive):
    --all               select all files in src/
    --staged            select staged files (with --check, checks staged index content)
    --diffbase=BASE     select files that differ from BASE (default: origin/master)
    FILE...             select specific files (filtered by C++ extensions and /ext/ exclusions)

Mode options:
    --check             check formatting without modifying files (exit non-zero on issues)
    --version           print resolved clang-format version and exit
    -h, --help          show this help message

Resolution order:
  1. \$CLANG_FORMAT environment variable (if set)
  2. Local clang-format or clang-format-${CLANG_FORMAT_MAJOR} if it already matches ${CLANG_FORMAT_VERSION}
  3. uv (uv tool run clang-format==${CLANG_FORMAT_VERSION})
  4. pipx (pipx run --spec clang-format==${CLANG_FORMAT_VERSION} clang-format)
  5. Local clang-format-${CLANG_FORMAT_MAJOR} or clang-format (with version-mismatch warning)
EOF
}

function version_matches() {
    local version_output="$1"
    case " $version_output" in
        *" version ${CLANG_FORMAT_VERSION}"|*" version ${CLANG_FORMAT_VERSION}"[!0-9.]*)
            return 0
            ;;
        *)
            return 1
            ;;
    esac
}

# Resolve clang-format command so macOS, Linux, Windows/MSYS2, and CI run the same version.
function resolve_clang_format() {
    CLANG_FORMAT_CMD=()
    if [ -n "${CLANG_FORMAT:-}" ]; then
        CLANG_FORMAT_CMD=("$CLANG_FORMAT")
    elif command -v clang-format >/dev/null 2>&1 && version_matches "$(clang-format --version 2>/dev/null || true)"; then
        CLANG_FORMAT_CMD=("clang-format")
    elif command -v "clang-format-${CLANG_FORMAT_MAJOR}" >/dev/null 2>&1 && version_matches "$("clang-format-${CLANG_FORMAT_MAJOR}" --version 2>/dev/null || true)"; then
        CLANG_FORMAT_CMD=("clang-format-${CLANG_FORMAT_MAJOR}")
    elif command -v uv >/dev/null 2>&1; then
        local -a uv_args=(tool run --quiet --no-build --from "clang-format==${CLANG_FORMAT_VERSION}")
        # Under MSYS2, avoid MinGW Python (incompatible with win_amd64 PyPI wheels)
        if [ -n "${MSYSTEM:-}" ]; then
            uv_args+=(--managed-python)
        fi
        # Avoid PyPI index revalidation when the pinned wheel is already cached locally
        if uv "${uv_args[@]}" --offline clang-format --version >/dev/null 2>&1; then
            uv_args+=(--offline)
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
    CHECK_CMD=("${CLANG_FORMAT_CMD[@]}" --style=file --dry-run --Werror)
    VERSION_CMD=("${CLANG_FORMAT_CMD[@]}" --version)
}

function format_scope_name() {
    if [ "$1" == "files" ]; then
        echo "FILE..."
    else
        echo "--$1"
    fi
}

function set_scope() {
    local new_scope="$1"
    if [ -n "$SCOPE" ] && [ "$SCOPE" != "$new_scope" ]; then
        echo "Error: cannot combine scope options ($(format_scope_name "$SCOPE") and $(format_scope_name "$new_scope"))" >&2
        exit 1
    fi
    SCOPE="$new_scope"
}

# Filter out any files that shouldn't be auto-formatted (e.g., /ext/, findversion.h).
function add_if_formattable() {
    case "$1" in
        ""|*/ext/*|ext/*|findversion.h|*/findversion.h) return 0 ;;
        *.h|*.hpp|*.cc|*.cpp) FILES+=("$1") ;;
    esac
}

function filter_and_add_files() {
    local raw_files="$1"
    local line
    while IFS= read -r line; do
        add_if_formattable "$line"
    done <<< "$raw_files"
}

function collect_all_files() {
    local raw_files
    raw_files=$(find src \( -name "*.h" -o -name "*.hpp" -o -name "*.cc" -o -name "*.cpp" \))
    filter_and_add_files "$raw_files"
}

# collect files that differ from DIFFBASE.
function collect_changed_files() {
    local ancestor raw_files
    ancestor=$(git merge-base HEAD "$DIFFBASE")
    raw_files=$(git -c core.quotepath=false --no-pager diff --name-only --diff-filter=ACMR "$ancestor" -- src)
    filter_and_add_files "$raw_files"
}

function collect_staged_files() {
    local raw_files
    raw_files=$(git -c core.quotepath=false --no-pager diff --name-only --diff-filter=ACMR --cached -- src)
    filter_and_add_files "$raw_files"
}

function check_staged_index() {
    local file status=0
    for file in "${FILES[@]}"; do
        if ! git show ":$file" | "${CHECK_CMD[@]}" --assume-filename="$file"; then
            status=1
        fi
    done
    return "$status"
}

function run_clang_format() {
    local -a cmd
    if ((CHECK)); then
        cmd=("${CHECK_CMD[@]}")
    else
        cmd=("${FORMAT_CMD[@]}")
    fi

    if ((${#FILES[@]} == 0)); then
        if ((CHECK)); then
            echo "No files to check, exiting..."
        else
            echo "No files to format, exiting..."
        fi
        return 0
    fi

    if [ "$SCOPE" != "all" ]; then
        if ((CHECK)); then
            echo "Checking files:"
        else
            echo "Reformatting files:"
        fi
        printf '%s\n' "${FILES[@]}"
    fi

    if ((CHECK)) && [ "$SCOPE" == "staged" ]; then
        check_staged_index
    else
        printf '%s\0' "${FILES[@]}" | xargs -0 "${cmd[@]}" --
    fi
}

# parse options
POSITIONAL_FILES=()
PARSE_OPTS=1
for PARAM in "$@"; do
    if ((PARSE_OPTS)); then
        case "$PARAM" in
            --)
                PARSE_OPTS=0
                continue
                ;;
            --diffbase=*)
                VALUE="${PARAM#*=}"
                if [ -z "$VALUE" ]; then
                    echo "Error: script option --diffbase=BASE requires a non-empty value" >&2
                    exit 1
                fi
                set_scope "diffbase"
                DIFFBASE="$VALUE"
                continue
                ;;
            --diffbase)
                echo "Error: script option --diffbase=BASE requires a non-empty value" >&2
                exit 1
                ;;
            --check)
                CHECK=1
                continue
                ;;
            --all)
                set_scope "all"
                continue
                ;;
            --staged)
                set_scope "staged"
                continue
                ;;
            --version)
                SHOWVERSION=1
                continue
                ;;
            -h|--help)
                usage
                exit 0
                ;;
            -*)
                echo "Error: unknown option: $PARAM" >&2
                echo "Run '$(basename "$0") -h' for usage." >&2
                exit 1
                ;;
        esac
    fi
    set_scope "files"
    POSITIONAL_FILES+=("$PARAM")
done

if (( !PARSE_OPTS && ${#POSITIONAL_FILES[@]} == 0 )); then
    echo "Error: '--' requires at least one FILE argument" >&2
    exit 1
fi

resolve_clang_format

if ((SHOWVERSION)); then
    "${VERSION_CMD[@]}"
    exit 0
fi

if [ -z "$SCOPE" ]; then
    SCOPE="changed"
fi

if ((CHECK)); then
    ACTION_VERB="Checking"
else
    ACTION_VERB="Reformatting"
fi

case "$SCOPE" in
    all)
        MESSAGE="$ACTION_VERB all files..."
        ;;
    staged)
        if ((CHECK)); then
            MESSAGE="$ACTION_VERB staged files (git index)..."
        else
            MESSAGE="$ACTION_VERB staged files..."
        fi
        ;;
    changed|diffbase)
        MESSAGE="$ACTION_VERB files that differ from $DIFFBASE..."
        ;;
    files)
        MESSAGE="$ACTION_VERB specified files..."
        ;;
esac

if [ "$SCOPE" != "files" ]; then
    cd "$ROOT_DIR"
fi

echo "$MESSAGE"
DETECTED_VERSION="$("${VERSION_CMD[@]}")"
echo "$DETECTED_VERSION"
if ! version_matches "$DETECTED_VERSION"; then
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
    changed|diffbase)
        collect_changed_files
        ;;
    files)
        for line in "${POSITIONAL_FILES[@]}"; do
            add_if_formattable "$line"
        done
        ;;
esac

RETURN_VALUE=0
run_clang_format || RETURN_VALUE=$?

printf 'Completed with %s\n' "$DETECTED_VERSION"
exit "$RETURN_VALUE"
