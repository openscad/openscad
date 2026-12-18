#!/usr/bin/env python3
"""Rerun crashed ctest cases under a debugger and print their backtraces.

Meant for CI after a failed ctest run: it reads Testing/Temporary/LastTest.log,
picks the tests whose PythonSCAD process died from a signal (e.g. "failed with
return code -11"), and reruns exactly that PythonSCAD command line, with the
test's ctest environment and working directory, under lldb (macOS) or gdb
(elsewhere). Never fails itself, so it can't hide the real test result.

Usage: crash-backtraces.py [--max N] [--timeout S] [--debugger lldb|gdb] [BUILD_DIR]
"""

import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

CHUNK_RE = re.compile(r'([0-9]+/[0-9]+ Testing:.*?time elapsed.*?\n)', re.S)
NAME_RE = re.compile(r'[0-9]+/[0-9]+ Testing: (\S+)')
CMDLINE_RE = re.compile(r'^run_test\(\) cmdline: (.*)$', re.M)
SIGNAL_RE = re.compile(r'return code -([0-9]+)|Segmentation fault|SegFault|Abort trap')


def crashed_tests(log_text):
    """Yield (test name, PythonSCAD argv) of every test whose process got a signal."""
    for chunk in CHUNK_RE.findall(log_text):
        if not SIGNAL_RE.search(chunk):
            continue
        name = NAME_RE.search(chunk)
        cmd = CMDLINE_RE.search(chunk)
        if name and cmd:
            yield name.group(1), shlex.split(cmd.group(1))


def ctest_properties(build_dir):
    """Map test name -> (environment dict, working directory) as ctest would run it."""
    try:
        out = subprocess.run(['ctest', '--show-only=json-v1'], cwd=build_dir,
                             capture_output=True, text=True, check=True).stdout
        tests = json.loads(out).get('tests', [])
    except (OSError, subprocess.CalledProcessError, json.JSONDecodeError) as e:
        print(f'warning: could not query ctest properties: {e}')
        return {}
    result = {}
    for t in tests:
        env, cwd = {}, build_dir
        for prop in t.get('properties', []):
            if prop.get('name') == 'ENVIRONMENT':
                for item in prop.get('value', []):
                    key, _, value = item.partition('=')
                    env[key] = value
            elif prop.get('name') == 'WORKING_DIRECTORY':
                cwd = prop.get('value') or build_dir
        result[t.get('name')] = (env, cwd)
    return result


def debugger_argv(debugger, argv):
    if debugger == 'lldb':
        # -k commands run only if the process stops on a crash
        return ['lldb', '--batch', '-o', 'run',
                '-k', 'thread backtrace all', '-k', 'register read', '-k', 'quit',
                '--'] + argv
    return ['gdb', '-q', '-batch', '-ex', 'run', '-ex', 'thread apply all bt',
            '-ex', 'info registers', '--args'] + argv


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('build_dir', nargs='?', default='.')
    parser.add_argument('--max', type=int, default=5, help='at most this many tests (default 5)')
    parser.add_argument('--timeout', type=int, default=300, help='seconds per test (default 300)')
    parser.add_argument('--debugger', choices=['lldb', 'gdb'],
                        default='lldb' if sys.platform == 'darwin' else 'gdb')
    args = parser.parse_args()

    build_dir = os.path.abspath(args.build_dir)
    log = os.path.join(build_dir, 'Testing', 'Temporary', 'LastTest.log')
    try:
        with open(log, encoding='utf-8', errors='replace') as f:
            text = f.read()
    except OSError as e:
        print(f'No ctest log to inspect ({e}).')
        return 0

    crashes = list(crashed_tests(text))
    if not crashes:
        print('No crashed tests found in LastTest.log.')
        return 0
    if not shutil.which(args.debugger):
        print(f'{args.debugger} not found; crashed tests: ' + ', '.join(n for n, _ in crashes))
        return 0

    print(f'{len(crashes)} crashed test(s): ' + ', '.join(n for n, _ in crashes))
    props = ctest_properties(build_dir)
    for name, argv in crashes[:args.max]:
        env_extra, cwd = props.get(name, ({}, build_dir))
        env = dict(os.environ, **env_extra)
        cmd = debugger_argv(args.debugger, argv)
        print(f'\n::group::Backtrace of {name}', flush=True)
        print('$ ' + shlex.join(cmd), flush=True)
        try:
            subprocess.run(cmd, cwd=cwd, env=env, timeout=args.timeout,
                           stdin=subprocess.DEVNULL, check=False)
        except subprocess.TimeoutExpired:
            print(f'(debugger timed out after {args.timeout} s)')
        except OSError as e:
            print(f'(could not start debugger: {e})')
        print('::endgroup::', flush=True)
    if len(crashes) > args.max:
        print(f'\n{len(crashes) - args.max} more crashed test(s) skipped (--max {args.max}).')
    return 0


if __name__ == '__main__':
    sys.exit(main())
