#!/bin/bash
# 0.3.2 security review M-28.1: hermit-xcode-root.sh, the root part of installing Xcode from a
# .xip. Root may run nothing from the copy before it is root:wheel and signed by Apple; a failed
# check leaves nothing in /Applications. Stubs log their argv. $1: hermit-xcode-root.sh
set -u
base=$(mktemp -d /tmp/hermit-xcode-root-tests.XXXXXXXX)
cleanup() {
    case "$base" in /tmp/hermit-xcode-root-tests.*) rm -rf -- "$base" ;; *) exit 1 ;; esac
}
trap cleanup EXIT
fail=0
check() { "$@" || { echo "FAIL ($case): $*"; fail=1; }; }

mkdir -p "$base/bin"
for t in chown xcode-select DevToolsSecurity dseditgroup; do
    printf '#!/bin/sh\nprintf "%%s\\n" "%s $*" >> "$LOG"\n' "$t" > "$base/bin/$t"
done
# codesign: logs, and fails when CODESIGN_FAIL is set (a changed or unsigned copy).
printf '#!/bin/sh\nprintf "%%s\\n" "codesign $*" >> "$LOG"\n[ -z "${CODESIGN_FAIL-}" ]\n' > "$base/bin/codesign"
printf '#!/bin/sh\nprintf "%%s\\n" "ditto $*" >> "$LOG"\nexec cp -R "$1" "$2"\n' > "$base/bin/ditto"
chmod +x "$base/bin/"*

# run <case> <licence> [env...]: a fresh unpacked Xcode.app and /Applications, then the script.
run() {
    case=$1; licence=$2; shift 2
    rm -rf "$base/apps" "$base/stage"; mkdir -p "$base/apps" "$base/stage/Xcode.app/Contents/Developer/usr/bin"
    printf '#!/bin/sh\nprintf "%%s\\n" "xcodebuild $*" >> "$LOG"\n' > "$base/stage/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
    chmod +x "$base/stage/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
    LOG=$base/$case.log; : > "$LOG"
    out=$(env "$@" PATH="$base/bin:/usr/bin:/bin" LOG="$LOG" HERMIT_APPS_DIR="$base/apps" \
          sh -s -- "$base/stage/Xcode.app" 7 wsm "$licence" < "$script" 2>&1)
    rc=$?
}
line() { grep -n -m1 -- "$1" "$LOG" | cut -d: -f1; }
script=$1

run accept accept
check test "$rc" = 0
check test -x "$base/apps/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
check test ! -e "$base/apps/.hermit-xcode-7"
check test ! -e "$base/stage/Xcode.app"        # the user's unpacked copy is removed
check grep -qx "ditto $base/stage/Xcode.app $base/apps/.hermit-xcode-7/Xcode.app" "$LOG"
check grep -qx "chown -R root:wheel $base/apps/.hermit-xcode-7/Xcode.app" "$LOG"
check grep -qx "codesign --verify --strict --test-requirement==anchor apple $base/apps/.hermit-xcode-7/Xcode.app" "$LOG"
check grep -qx "codesign --verify --strict --test-requirement==anchor apple $base/apps/.hermit-xcode-7/Xcode.app/Contents/Developer/usr/bin/xcodebuild" "$LOG"
check grep -qx 'xcodebuild -license accept' "$LOG"
check grep -qx 'xcodebuild -runFirstLaunch' "$LOG"
check grep -qx "xcode-select -s $base/apps/Xcode.app/Contents/Developer" "$LOG"
check grep -qx 'dseditgroup -o edit -a wsm -t user _developer' "$LOG"
# root runs nothing from Xcode before it is root-owned and its signature is checked
check test "$(line '^chown')" -lt "$(line '^codesign')"
check test "$(line '^codesign')" -lt "$(line '^xcode-select')"
check test "$(line '^codesign')" -lt "$(line '^xcodebuild')"

run no-licence no
check test "$rc" = 0
check test "$(grep -c -- '-license\|-runFirstLaunch' "$LOG")" = 0
check grep -q 'STAGE Xcode is installed. Open it once in macOS to accept its licence.' <<< "$out"

run unsigned accept CODESIGN_FAIL=1
check test "$rc" = 1
check grep -q '^ERROR Xcode.app is not signed by Apple, or it changed after it was unpacked' <<< "$out"
check test "$(grep -c '^xcodebuild\|^xcode-select\|^DevToolsSecurity' "$LOG")" = 0
check test ! -e "$base/apps/Xcode.app"
check test ! -e "$base/apps/.hermit-xcode-7"

case=bad-args
for args in "$base/stage/Xcode.app x wsm accept" "$base/stage/Xcode.app 7 'w;sm' accept" "$base/stage/.Xcode.app 7 wsm accept" "$base/stage/Xcode 7 wsm accept"; do
    LOG=$base/bad.log; : > "$LOG"
    eval "set -- $args"
    env PATH="$base/bin:/usr/bin:/bin" LOG="$LOG" HERMIT_APPS_DIR="$base/apps" sh -s -- "$@" < "$script" >/dev/null 2>&1
    check test "$?" = 1
    check test ! -s "$LOG"
done
[ "$fail" = 0 ] && echo "hermit-xcode-root-tests: ok"
exit $fail
