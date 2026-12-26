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

DOALL=0
CHECKALL=0
DOSTAGED=0
DIFFBASE="origin/master"

FORMAT_CMD=(clang-format -i --style=file)
CHECK_CMD=("${FORMAT_CMD[@]}" --dry-run --Werror)
VERSION_CMD=(clang-format --version)

function usage() {
    local script
    script=$(basename "$0")
    cat << EOF
Usage: $script [--all|--staged|--check|--diffbase=BASE]

Runs clang-format on files. Default scope is files changed from origin/master.

    --all               format all files
    --staged            format staged files
    --check             check files, do not make changes
    --diffbase=BASE     format files that differ from BASE

EOF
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
    raw_files=$(find "$ROOT_DIR/src" \( -name "*.h" -o -name "*.hpp" -o -name "*.cc" -o -name "*.cpp" \) -a -not -name findversion.h)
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
    cd "$ROOT_DIR"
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
        -h)
            usage
            exit
            ;;
    esac
done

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
    changed)
        collect_changed_files
        ;;
esac

run_clang_format
RETURN_VALUE=$?

printf 'Completed with '
"${VERSION_CMD[@]}"
exit "$RETURN_VALUE"
