#!/usr/bin/env bash
# Test generated completion scripts under real shells.
# Usage: test_shell.sh [path-to-deploy-binary]
# If no binary is given, the project is built first.
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"

DEPLOY_BIN="${1:-}"
if [ -z "$DEPLOY_BIN" ]; then
    cmake -S "$ROOT" -B "$ROOT/build" -DCSUGGEST_BUILD_TESTS=OFF >/dev/null 2>&1
    cmake --build "$ROOT/build" --target deploy >/dev/null 2>&1
    DEPLOY_BIN="$ROOT/build/deploy"
fi
DEPLOY_BIN="$(cd "$(dirname "$DEPLOY_BIN")" && pwd)/$(basename "$DEPLOY_BIN")"
[ -x "$DEPLOY_BIN" ] || { echo "deploy binary not found: $DEPLOY_BIN"; exit 1; }

# The generated scripts invoke the program by name; make it resolvable.
export PATH="$(dirname "$DEPLOY_BIN"):$PATH"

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
"$DEPLOY_BIN" completion bash > "$gen"
# shellcheck disable=SC1090
source "$gen"

COMP_WORDS=(deploy "")
COMP_CWORD=1
COMPREPLY=()
_deploy
expect_contains "bash subcommand prod" "prod" "${COMPREPLY[*]:-}"
expect_contains "bash subcommand staging" "staging" "${COMPREPLY[*]:-}"

COMP_WORDS=(deploy prod --region "")
COMP_CWORD=3
COMPREPLY=()
_deploy
expect_contains "bash region us" "us" "${COMPREPLY[*]:-}"
expect_contains "bash region eu" "eu" "${COMPREPLY[*]:-}"
expect_contains "bash region asia" "asia" "${COMPREPLY[*]:-}"

COMP_WORDS=(deploy prod --tag "v1.4")
COMP_CWORD=3
COMPREPLY=()
_deploy
expect_contains "bash tag v1.4.0" "v1.4.0" "${COMPREPLY[*]:-}"
expect_contains "bash tag v1.4.1" "v1.4.1" "${COMPREPLY[*]:-}"

COMP_WORDS=(deploy prod "--")
COMP_CWORD=2
COMPREPLY=()
_deploy
expect_contains "bash flag --region" "--region" "${COMPREPLY[*]:-}"
expect_contains "bash flag --verbose (global)" "--verbose" "${COMPREPLY[*]:-}"
rm -f "$gen"

# ---- deploy error paths (regression) ----
errfile="$(mktemp)"
if "$DEPLOY_BIN" completion tcsh > /dev/null 2>"$errfile"; then
    echo "FAIL: completion tcsh should exit non-zero"
    fail=1
else
    expect_contains "completion unknown shell message" "unknown shell" "$(cat "$errfile")"
    expect_contains "completion unknown shell lists bash" "bash" "$(cat "$errfile")"
    expect_contains "completion unknown shell lists powershell" "powershell" "$(cat "$errfile")"
fi
if "$DEPLOY_BIN" completion > /dev/null 2>"$errfile"; then
    echo "FAIL: bare completion should exit non-zero"
    fail=1
else
    expect_contains "completion missing shell message" "requires a shell" "$(cat "$errfile")"
fi
rm -f "$errfile"

# ---- zsh ----
if command -v zsh >/dev/null 2>&1; then
    zgen="$(mktemp)"
    "$DEPLOY_BIN" completion zsh > "$zgen"
    if zsh -n "$zgen"; then
        echo "ok: zsh syntax"
    else
        echo "FAIL: zsh syntax"
        fail=1
    fi
    # Root dispatch with stubbed helpers: completes subcommands.
    zout="$(zsh -c '
        compdef() { :; }
        source "$1"
        _arguments() { print -r -- "ARGS:$*"; }
        _describe() { print -r -- "DESC:${_cmds[@]}"; }
        compadd() { print -r -- "COMPADD:$*"; }
        words=(deploy "")
        CURRENT=2
        _deploy
    ' _ "$zgen" 2>&1)"
    expect_contains "zsh subcommand prod" "prod:Deploy to production" "$zout"
    expect_contains "zsh subcommand staging" "staging:Deploy to staging" "$zout"
    # Subcommand dispatch: _arguments specs for prod include the choices.
    zout="$(zsh -c '
        compdef() { :; }
        source "$1"
        _arguments() { print -r -- "ARGS:$*"; }
        _describe() { print -r -- "DESC:${_cmds[@]}"; }
        compadd() { print -r -- "COMPADD:$*"; }
        words=(deploy prod --region "")
        CURRENT=4
        _deploy
    ' _ "$zgen" 2>&1)"
    expect_contains "zsh region choices" "(us eu asia)" "$zout"
    expect_contains "zsh region spec" "--region=" "$zout"
    # Custom completer helper runs the real __complete protocol.
    zout="$(zsh -c '
        compdef() { :; }
        source "$1"
        compadd() { print -r -- "COMPADD:${_vals[@]}"; }
        _deploy_prod_tag
    ' _ "$zgen" 2>&1)"
    expect_contains "zsh custom tag v1.4.0" "v1.4.0" "$zout"
    expect_contains "zsh custom tag v1.4.1" "v1.4.1" "$zout"
    rm -f "$zgen"
else
    echo "skip: zsh not installed"
fi

# ---- fish ----
if command -v fish >/dev/null 2>&1; then
    fgen="$(mktemp)"
    "$DEPLOY_BIN" completion fish > "$fgen"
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
    "$DEPLOY_BIN" completion powershell > "$pgen"
    echo "skip: powershell runtime check not implemented"
    rm -f "$pgen"
else
    echo "skip: pwsh not installed"
fi

exit "$fail"
