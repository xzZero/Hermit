#!/bin/bash
# 0.3.2 security review M-28.1, M-28.5: hermit-xcode-root.sh installs Xcode from a .xip as root.
# Root unpacks into its own stage folder, checks the whole bundle (codesign --deep) there, runs
# xcodebuild only from there, and moves Xcode into /Applications last; a failed check leaves
# nothing in /Applications and no stage. Stubs log their argv. $1: hermit-xcode-root.sh
set -u
base=$(mktemp -d /tmp/hermit-xcode-root-tests.XXXXXXXX)
cleanup() {
    case "$base" in /tmp/hermit-xcode-root-tests.*) rm -rf -- "$base" ;; *) exit 1 ;; esac
}
trap cleanup EXIT
script=$1
fail=0
check() { "$@" || { echo "FAIL ($case): $*"; fail=1; }; }

mkdir -p "$base/bin"
for t in chown xcode-select DevToolsSecurity dseditgroup; do
    printf '#!/bin/sh\nprintf "%%s\\n" "%s $*" >> "$LOG"\n' "$t" > "$base/bin/$t"
done
printf '#!/bin/sh\nprintf "%%s\\n" "codesign $*" >> "$LOG"\n[ -z "${CODESIGN_FAIL-}" ]\n' > "$base/bin/codesign"
printf '#!/bin/sh\necho "${LIPO_ARCHS-x86_64 arm64}"\n' > "$base/bin/lipo"
printf '#!/bin/sh\necho "${STAT_OUT-root 755}"\n' > "$base/bin/stat"
printf '#!/bin/sh\ncase "$2" in *Identifier*) echo "${BUNDLE_ID-com.apple.dt.Xcode}" ;; *) echo Xcode ;; esac\n' > "$base/bin/PlistBuddy"
# xip --expand <file>: makes Xcode.app in the current folder, with an xcodebuild that logs its own path.
cat > "$base/bin/xip" <<'EOF'
#!/bin/sh
printf '%s\n' "xip $* (in $PWD)" >> "$LOG"
mkdir -p Xcode.app/Contents/Developer/usr/bin Xcode.app/Contents/MacOS
printf '#!/bin/sh\nprintf "%%s\\n" "xcodebuild $0 $*" >> "$LOG"\n' > Xcode.app/Contents/Developer/usr/bin/xcodebuild
chmod +x Xcode.app/Contents/Developer/usr/bin/xcodebuild
EOF
# ditto <src> <dst>: copies the app (an opened .dmg or an unpacked .zip) as given.
printf '#!/bin/sh\nprintf "%%s\\n" "ditto $* (in $PWD)" >> "$LOG"\ncp -R "$1" "$2"\n' > "$base/bin/ditto"
chmod +x "$base/bin/"*
printf 'xar!' > "$base/7-Xcode_26.6_Universal.xip"
# The Xcode a .dmg or .zip held, as wsm-install.sh (root) found it in its own work folder.
mkdir -p "$base/work/Xcode.app/Contents/Developer/usr/bin" "$base/work/Xcode.app/Contents/MacOS"
printf '#!/bin/sh\nprintf "%%s\\n" "xcodebuild $0 $*" >> "$LOG"\n' > "$base/work/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
chmod +x "$base/work/Xcode.app/Contents/Developer/usr/bin/xcodebuild"

# run <case> <licence> [VAR=value...]: a fresh /Applications and stage root, then the script.
run() {
    case=$1; licence=$2; shift 2
    rm -rf "$base/apps" "$base/lib"; mkdir -p "$base/apps"
    LOG=$base/$case.log; : > "$LOG"
    out=$(env "$@" PATH="$base/bin:/usr/bin:/bin" LOG="$LOG" HERMIT_APPS_DIR="$base/apps" HERMIT_STAGE_ROOT="$base/lib/Hermit/xcode-stage" \
          HERMIT_PLISTBUDDY="$base/bin/PlistBuddy" sh -s -- "${SRC-$base/7-Xcode_26.6_Universal.xip}" 7 wsm "$licence" < "$script" 2>&1)
    rc=$?
}
line() { grep -n -m1 -- "$1" "$LOG" | cut -d: -f1; }
stage=$base/lib/Hermit/xcode-stage/7

run accept accept
check test "$rc" = 0
check test -x "$base/apps/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
check test ! -e "$stage"
check grep -qx "XCODE $base/apps/Xcode.app" <<< "$out"   # the host reports this app
check grep -qx "xip --expand $base/7-Xcode_26.6_Universal.xip (in $stage)" "$LOG"
check grep -qx "chown -R root:wheel $stage/Xcode.app" "$LOG"
check grep -qx "codesign --verify --deep --strict --test-requirement==anchor apple $stage/Xcode.app" "$LOG"
# xcodebuild runs only from root's stage, never from /Applications
check grep -qx "xcodebuild $stage/Xcode.app/Contents/Developer/usr/bin/xcodebuild -license accept" "$LOG"
check grep -qx "xcodebuild $stage/Xcode.app/Contents/Developer/usr/bin/xcodebuild -runFirstLaunch" "$LOG"
check test "$(grep -c "^xcodebuild $base/apps" "$LOG")" = 0
check grep -qx "xcode-select -s $base/apps/Xcode.app/Contents/Developer" "$LOG"
check grep -qx 'dseditgroup -o edit -a wsm -t user _developer' "$LOG"
check test "$(line '^xip')" -lt "$(line '^chown -R')"
check test "$(line '^chown -R')" -lt "$(line '^codesign')"
check test "$(line '^codesign')" -lt "$(line '^xcodebuild')"
check test "$(line '^xcodebuild')" -lt "$(line '^xcode-select')"   # the move comes after xcodebuild

run no-licence no
check test "$rc" = 0
check test "$(grep -c '^xcodebuild' "$LOG")" = 0
check grep -q 'STAGE Xcode is installed. Open it once in macOS to accept its licence.' <<< "$out"

refused() {   # <case> <error text> [VAR=value...]: nothing run from the bundle, nothing left
    local c=$1 text=$2; shift 2
    run "$c" accept "$@"
    check test "$rc" = 1
    check grep -q "^ERROR $text" <<< "$out"
    check test "$(grep -c '^xcodebuild\|^xcode-select\|^DevToolsSecurity' "$LOG")" = 0
    check test ! -e "$base/apps/Xcode.app"
    check test ! -e "$stage"
}
refused unsigned 'Xcode.app is not signed by Apple, or it changed after it was unpacked' CODESIGN_FAIL=1
refused arm-only 'Xcode.app is built only for Apple silicon Macs (arm64)' LIPO_ARCHS=arm64
refused not-xcode 'Xcode is not Xcode' BUNDLE_ID=com.example.Other
refused parent-writable "$base/lib/Hermit must belong to root and be writable only by root" 'STAT_OUT=root 775'
refused parent-not-root "$base/lib/Hermit must belong to root" 'STAT_OUT=wsm 755'

# Review (after #27/#28): Xcode from a .dmg or .zip takes the same root path. Root copies the app
# into its stage, and every step after that is the .xip's: chown, Apple's signature, xcodebuild
# from the stage, the move into /Applications last.
SRC=$base/work/Xcode.app run from-app accept
check test "$rc" = 0
check grep -qx "XCODE $base/apps/Xcode.app" <<< "$out"
check test -x "$base/apps/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
check test -d "$base/work/Xcode.app"   # wsm-install.sh's own folder: it removes that itself
check test ! -e "$stage"
check grep -q "^ditto $base/work/Xcode.app $stage/Xcode.app" "$LOG"
check test "$(grep -c '^xip' "$LOG")" = 0
check grep -qx "codesign --verify --deep --strict --test-requirement==anchor apple $stage/Xcode.app" "$LOG"
check grep -qx "xcodebuild $stage/Xcode.app/Contents/Developer/usr/bin/xcodebuild -license accept" "$LOG"
check test "$(grep -c "^xcodebuild $base/" "$LOG")" = "$(grep -c "^xcodebuild $stage/" "$LOG")"
check test "$(line '^ditto')" -lt "$(line '^chown -R')"
check test "$(line '^chown -R')" -lt "$(line '^codesign')"
check test "$(line '^codesign')" -lt "$(line '^xcodebuild')"
check test "$(line '^xcodebuild')" -lt "$(line '^xcode-select')"
SRC=$base/work/Xcode.app refused from-app-unsigned 'Xcode.app is not signed by Apple, or it changed after it was unpacked' CODESIGN_FAIL=1
SRC=$base/work/Xcode.app refused from-app-arm-only 'Xcode.app is built only for Apple silicon Macs (arm64)' LIPO_ARCHS=arm64

case=stage-link
rm -rf "$base/apps" "$base/lib"; mkdir -p "$base/apps" "$base/lib/Hermit" "$base/elsewhere"
ln -s "$base/elsewhere" "$base/lib/Hermit/xcode-stage" 2>/dev/null
if [ -L "$base/lib/Hermit/xcode-stage" ]; then   # Git Bash may copy instead of linking
    LOG=$base/link.log; : > "$LOG"
    env PATH="$base/bin:/usr/bin:/bin" LOG="$LOG" HERMIT_APPS_DIR="$base/apps" HERMIT_STAGE_ROOT="$base/lib/Hermit/xcode-stage" \
        HERMIT_PLISTBUDDY="$base/bin/PlistBuddy" sh -s -- "$base/7-Xcode_26.6_Universal.xip" 7 wsm accept < "$script" >/dev/null 2>&1
    check test "$?" = 1
    check test ! -s "$LOG"
fi

case=bad-args
for args in "$base/7-Xcode_26.6_Universal.xip x wsm accept" "$base/7-Xcode_26.6_Universal.xip 7 'w;sm' accept" \
            "$base/7-Xcode_26.6_Universal.dmg 7 wsm accept" "$base/missing.xip 7 wsm accept" \
            "$base/missing.app 7 wsm accept" "$base/7-Xcode_26.6_Universal.xip.app 7 wsm accept"; do
    LOG=$base/bad.log; : > "$LOG"
    eval "set -- $args"
    env PATH="$base/bin:/usr/bin:/bin" LOG="$LOG" HERMIT_APPS_DIR="$base/apps" HERMIT_STAGE_ROOT="$base/lib/Hermit/xcode-stage" \
        sh -s -- "$@" < "$script" >/dev/null 2>&1
    check test "$?" = 1
    check test ! -s "$LOG"
done
[ "$fail" = 0 ] && echo "hermit-xcode-root-tests: ok"
exit $fail
