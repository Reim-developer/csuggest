#!/usr/bin/env bash
# Test generated completion scripts for the todo example under real shells.
# Usage: test_shell_todo.sh [path-to-todo-binary]
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"

TODO_BIN="${1:-}"
if [ -z "$TODO_BIN" ]; then
    cmake -S "$ROOT" -B "$ROOT/build" -DCSUGGEST_BUILD_TESTS=OFF >/dev/null 2>&1
    cmake --build "$ROOT/build" --target todo >/dev/null 2>&1
    TODO_BIN="$ROOT/build/todo"
fi
TODO_BIN="$(cd "$(dirname "$TODO_BIN")" && pwd)/$(basename "$TODO_BIN")"
[ -x "$TODO_BIN" ] || { echo "todo binary not found: $TODO_BIN"; exit 1; }

# The generated scripts invoke the program by name; make it resolvable.
export PATH="$(dirname "$TODO_BIN"):$PATH"

fail=0
expect_contains() {
    local label="$1" needle="$2" hay="$3"
    if [[ "$hay" == *"$needle"* ]]; then
        echo "ok: $label"
    else
        echo "FAIL: $label (missing '$needle' in: $hay)"
        fail=1
    fi
}

# ---- bash ----
gen="$(mktemp)"
"$TODO_BIN" completion bash > "$gen"
# shellcheck disable=SC1090
source "$gen"

COMP_WORDS=(todo task "")
COMP_CWORD=2
COMPREPLY=()
_todo
expect_contains "bash task add" "add" "${COMPREPLY[*]:-}"
expect_contains "bash task list" "list" "${COMPREPLY[*]:-}"
expect_contains "bash task done" "done" "${COMPREPLY[*]:-}"

COMP_WORDS=(todo task add --priority "")
COMP_CWORD=4
COMPREPLY=()
_todo
expect_contains "bash priority low" "low" "${COMPREPLY[*]:-}"
expect_contains "bash priority medium" "medium" "${COMPREPLY[*]:-}"
expect_contains "bash priority high" "high" "${COMPREPLY[*]:-}"

COMP_WORDS=(todo task add --tags "")
COMP_CWORD=4
COMPREPLY=()
_todo
expect_contains "bash tags work" "work" "${COMPREPLY[*]:-}"
expect_contains "bash tags urgent" "urgent" "${COMPREPLY[*]:-}"

COMP_WORDS=(todo task add "--")
COMP_CWORD=3
COMPREPLY=()
_todo
expect_contains "bash flag --priority" "--priority" "${COMPREPLY[*]:-}"
expect_contains "bash flag --verbose (global)" "--verbose" "${COMPREPLY[*]:-}"
rm -f "$gen"

# ---- todo error paths (regression) ----
errfile="$(mktemp)"
if "$TODO_BIN" completion tcsh > /dev/null 2>"$errfile"; then
    echo "FAIL: completion tcsh should exit non-zero"
    fail=1
else
    expect_contains "completion unknown shell message" "unknown shell" "$(cat "$errfile")"
    expect_contains "completion unknown shell lists bash" "bash" "$(cat "$errfile")"
    expect_contains "completion unknown shell lists powershell" "powershell" "$(cat "$errfile")"
fi
if "$TODO_BIN" completion > /dev/null 2>"$errfile"; then
    echo "FAIL: bare completion should exit non-zero"
    fail=1
else
    expect_contains "completion missing shell message" "requires a shell" "$(cat "$errfile")"
fi
rm -f "$errfile"

# ---- zsh ----
if command -v zsh >/dev/null 2>&1; then
    zgen="$(mktemp)"
    "$TODO_BIN" completion zsh > "$zgen"
    if zsh -n "$zgen"; then
        echo "ok: zsh syntax"
    else
        echo "FAIL: zsh syntax"
        fail=1
    fi
    # Nested dispatch: _arguments specs for task add include the choices.
    zout="$(zsh -c '
        compdef() { :; }
        source "$1"
        _arguments() { print -r -- "ARGS:$*"; }
        _describe() { print -r -- "DESC:${_cmds[@]}"; }
        compadd() { print -r -- "COMPADD:$*"; }
        words=(todo task add --priority "")
        CURRENT=5
        _todo
    ' _ "$zgen" 2>&1)"
    expect_contains "zsh priority choices" "(low medium high)" "$zout"
    expect_contains "zsh priority spec" "--priority=" "$zout"
    # Custom completer helper runs the real __complete protocol.
    zout="$(zsh -c '
        compdef() { :; }
        source "$1"
        compadd() { print -r -- "COMPADD:${_vals[@]}"; }
        _todo_task_add_tags
    ' _ "$zgen" 2>&1)"
    expect_contains "zsh custom tags work" "work" "$zout"
    expect_contains "zsh custom tags urgent" "urgent" "$zout"
    rm -f "$zgen"
else
    echo "skip: zsh not installed"
fi

# ---- fish ----
if command -v fish >/dev/null 2>&1; then
    fgen="$(mktemp)"
    "$TODO_BIN" completion fish > "$fgen"
    if fish -n "$fgen" 2>/dev/null; then
        echo "ok: fish syntax"
    else
        echo "FAIL: fish syntax"
        fail=1
    fi
    rm -f "$fgen"
else
    echo "skip: fish not installed"
fi

# ---- powershell ----
if command -v pwsh >/dev/null 2>&1; then
    pgen="$(mktemp)"
    "$TODO_BIN" completion powershell > "$pgen"
    echo "skip: powershell runtime check not implemented"
    rm -f "$pgen"
else
    echo "skip: pwsh not installed"
fi

exit "$fail"
