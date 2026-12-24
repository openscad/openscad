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

SCOPE=""
CHECK=0
DIFFBASE="origin/master"

FORMAT_CMD=(clang-format -i --style=file)
CHECK_CMD=(clang-format --style=file --dry-run --Werror)
VERSION_CMD=(clang-format --version)

function usage() {
    local script
    script=$(basename "$0")
    cat << EOF
Usage: $script [--all|--staged|--diffbase=BASE] [--check]

Runs clang-format on C++ files in src/. Default scope is files changed from origin/master.

Scope options (mutually exclusive):
    --all               select all files in src/
    --staged            select staged files (with --check, checks staged index content)
    --diffbase=BASE     select files that differ from BASE (default: origin/master)

Mode options:
    --check             check formatting without modifying files (exit non-zero on issues)
    -h, --help          show this help message
EOF
}

function set_scope() {
    local new_scope="$1"
    if [ -n "$SCOPE" ] && [ "$SCOPE" != "$new_scope" ]; then
        echo "Error: cannot combine scope options (--$SCOPE and --$new_scope)" >&2
        exit 1
    fi
    SCOPE="$new_scope"
}

# Filter out any files that shouldn't be auto-formatted (e.g., /ext/, findversion.h).
function filter_and_add_files() {
    local raw_files="$1"
    local line
    while IFS= read -r line; do
        case "$line" in
            ""|*/ext/*|ext/*|findversion.h|*/findversion.h) continue ;;
            *.h|*.hpp|*.cc|*.cpp) FILES+=("$line") ;;
        esac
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
        printf '%s\0' "${FILES[@]}" | xargs -0 "${cmd[@]}"
    fi
}

# parse options
for PARAM in "$@"; do
    case "$PARAM" in
        --diffbase=*)
            VALUE="${PARAM#*=}"
            if [ -z "$VALUE" ]; then
                echo "Error: script option --diffbase=BASE requires a non-empty value" >&2
                exit 1
            fi
            set_scope "diffbase"
            DIFFBASE="$VALUE"
            ;;
        --diffbase)
            echo "Error: script option --diffbase=BASE requires a non-empty value" >&2
            exit 1
            ;;
        --check)
            CHECK=1
            ;;
        --all)
            set_scope "all"
            ;;
        --staged)
            set_scope "staged"
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Error: unknown option: $PARAM" >&2
            echo "Run '$(basename "$0") -h' for usage." >&2
            exit 1
            ;;
    esac
done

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
esac

cd "$ROOT_DIR"

echo "$MESSAGE"
"${VERSION_CMD[@]}"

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
esac

RETURN_VALUE=0
run_clang_format || RETURN_VALUE=$?

printf 'Completed with '
"${VERSION_CMD[@]}"
exit "$RETURN_VALUE"
