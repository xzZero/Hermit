#!/bin/bash
# P4 X1: the Xcode part of wsm-install.sh (zsh) is kept POSIX between "# >>> sh-testable" and
# "# <<< sh-testable"; this runs that part under sh with stubs that log their argv.
# $1: wsm-install.sh
set -u
base=$(mktemp -d /tmp/hermit-install-xcode-tests.XXXXXXXX)
cleanup() {
    case "$base" in /tmp/hermit-install-xcode-tests.*) rm -rf -- "$base" ;; *) exit 1 ;; esac
}
trap cleanup EXIT
sed -n '/^# >>> sh-testable/,/^# <<< sh-testable/p' "$1" > "$base/part.sh"
fail=0
check() { "$@" || { echo "FAIL ($case): $*"; fail=1; }; }
grep -q '^xcode_first_launch()' "$base/part.sh" || { echo "FAIL: no xcode_first_launch in the sh-testable part"; exit 1; }

mkdir -p "$base/bin" "$base/Xcode.app/Contents/Developer/usr/bin" "$base/Xcode.app/Contents/MacOS"
for t in sudo xcode-select dseditgroup lipo; do
    printf '#!/bin/sh\nprintf "%%s\\n" "%s $*" >> "$LOG"\n' "$t" > "$base/bin/$t"
done
printf 'while :; do case $1 in -n|-H) shift ;; -u) shift 2 ;; *) break ;; esac; done\nexec "$@"\n' >> "$base/bin/sudo"
printf 'echo "$LIPO_ARCHS"\n' >> "$base/bin/lipo"
printf '#!/bin/sh\nprintf "%%s\\n" "xcodebuild $*" >> "$LOG"\n' > "$base/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
chmod +x "$base/bin/"* "$base/Xcode.app/Contents/Developer/usr/bin/xcodebuild"
# /usr/sbin/DevToolsSecurity and /usr/libexec/PlistBuddy are absolute paths: missing here, harmless.

# run <case> <WSM_XCODE_LICENSE> <WSM_XCODE_IOS> <function> <args...>
run() {
    case=$1; shift
    LOG=$base/$case.log; : > "$LOG"
    out=$(PATH="$base/bin:$PATH" LOG="$LOG" WSM_XCODE_LICENSE="$1" WSM_XCODE_IOS="$2" LIPO_ARCHS="${LIPO_ARCHS-}" \
          sh -c '. "$0"; stage() { echo "STAGE $*" >&2; }; "$@"' "$base/part.sh" "${@:3}" 2>&1)
    rc=$?
}

# xcode_license_only_when_asked
run none "" "" xcode_first_launch "$base/Xcode.app"
check grep -q "^xcode-select -s $base/Xcode.app/Contents/Developer" "$LOG"
check test "$(grep -c -- '-license\|-runFirstLaunch\|-downloadPlatform' "$LOG")" = 0
check grep -q 'STAGE Xcode is installed. Open it once in macOS to accept its licence.' <<< "$out"

run accept accept "" xcode_first_launch "$base/Xcode.app"
check grep -qx 'xcodebuild -license accept' "$LOG"
check grep -qx 'xcodebuild -runFirstLaunch' "$LOG"
check test "$(grep -c -- '-downloadPlatform' "$LOG")" = 0

run ios accept 1 xcode_first_launch "$base/Xcode.app"
check grep -qx 'xcodebuild -downloadPlatform iOS -architectureVariant universal' "$LOG"
check test "$(grep -c '^sudo .*-downloadPlatform' "$LOG")" = 0   # as the user, not root

run ios-no-consent "" 1 xcode_first_launch "$base/Xcode.app"
check test "$(grep -c -- '-downloadPlatform\|-license' "$LOG")" = 0

# 0.3.2: hermitd runs the install as root (its privileged login); the iOS platform still
# downloads as the macOS user, and the licence steps run as root without sudo's help.
printf '#!/bin/sh\necho 0\n' > "$base/bin/id"; chmod +x "$base/bin/id"
run ios-as-root accept 1 xcode_first_launch "$base/Xcode.app"
check grep -qx "sudo -n -u wsm -H $base/Xcode.app/Contents/Developer/usr/bin/xcodebuild -downloadPlatform iOS -architectureVariant universal" "$LOG"
check grep -qx 'xcodebuild -downloadPlatform iOS -architectureVariant universal' "$LOG"
check grep -qx 'xcodebuild -license accept' "$LOG"
rm -f "$base/bin/id"

# host_gone (P7-S1): the host's ssh timeout closes the script's stdout/stderr while ditto runs.
# The next STAGE line must not kill the script (SIGPIPE) before Xcode's first-launch steps.
# The writer first fills the pipe until a write fails, so the reader is surely gone (no sleep).
case=host_gone; LOG=$base/$case.log; : > "$LOG"
PATH="$base/bin:$PATH" LOG="$LOG" WSM_XCODE_LICENSE=accept WSM_XCODE_IOS=1 sh -c '
    (trap "" PIPE; while printf x >&2 2>/dev/null; do :; done)
    . "$0"; stage() { echo "STAGE $*" >&2; }; xcode_first_launch "$1"' "$base/part.sh" "$base/Xcode.app" 2>&1 | true
check grep -qx 'xcodebuild -runFirstLaunch' "$LOG"
check grep -qx 'xcodebuild -downloadPlatform iOS -architectureVariant universal' "$LOG"
check grep -q '^dseditgroup -o edit -a wsm -t user _developer' "$LOG"

# intel_runnable: Apple silicon only refused (Xcode 27 may be), universal and unknown pass.
printf '#!/bin/sh\necho Xcode\n' > "$base/PlistBuddy"; chmod +x "$base/PlistBuddy"
export WSM_PLISTBUDDY=$base/PlistBuddy
LIPO_ARCHS='arm64' run armonly "" "" intel_runnable "$base/Xcode.app"
check test "$rc" = 1
check grep -q "^ERROR Xcode.app is built only for Apple silicon Macs (arm64)" <<< "$out"
check grep -qx "lipo -archs $base/Xcode.app/Contents/MacOS/Xcode" "$LOG"
LIPO_ARCHS='x86_64 arm64' run universal "" "" intel_runnable "$base/Xcode.app"
check test "$rc" = 0
LIPO_ARCHS='' run unknown "" "" intel_runnable "$base/Xcode.app"
check test "$rc" = 0
# Review M-27.5: root installs only its own copy of the user's file: a plain file (no link), in
# root's work folder, with the SHA-256 hermitd sent. A swapped or changed file is refused.
check grep -q '^take_input()' "$base/part.sh"
mkdir -p "$base/inbox" "$base/work"
printf 'app bytes\n' > "$base/inbox/A.zip"
sum=$(sha256sum "$base/inbox/A.zip" | cut -d' ' -f1)
take() {   # <case> <sha> <file>: runs take_input, prints the input path it chose
    case=$1
    out=$(work="$base/work" HERMIT_INSTALL_SHA256="$2" HERMIT_INSTALL_SIZE="${size-10}" WSM_SHA256=sha256sum PATH="$base/bin:$PATH" \
          sh -c '. "$0"; take_input "$1" && echo "INPUT=$input"' "$base/part.sh" "$3" 2>&1)
    rc=$?
}
take same "$sum" "$base/inbox/A.zip"
check test "$rc" = 0
check grep -qx "INPUT=$base/work/A.zip" <<< "$out"
check cmp -s "$base/inbox/A.zip" "$base/work/A.zip"
take changed "0000000000000000000000000000000000000000000000000000000000000000" "$base/inbox/A.zip"
check test "$rc" != 0
check test ! -e "$base/work/A.zip"
check grep -q "^ERROR " <<< "$out"
MSYS=winsymlinks:native ln -s "$base/inbox/A.zip" "$base/inbox/L.zip"
take link "$sum" "$base/inbox/L.zip"
check test "$rc" != 0
check test ! -e "$base/work/L.zip"
take missing_sum "" "$base/inbox/A.zip"
check test "$rc" != 0
# Review L-27.7: read as the user only, never by root's cp (it would follow a link swapped in after
# the check), and never more than the size hermitd sent (a FIFO or device could fill the disk).
check test "$(grep -c 'cp -c' "$base/part.sh")" = 0
cp "$base/inbox/A.zip" "$base/sum.zip"; printf 'more' >> "$base/inbox/A.zip"   # grown after hashing
take grown "$sum" "$base/inbox/A.zip"
check test "$rc" = 0
check cmp -s "$base/work/A.zip" "$base/sum.zip"   # only the sent size was read
cp "$base/sum.zip" "$base/inbox/A.zip"
size= take no_size "$sum" "$base/inbox/A.zip"
check test "$rc" != 0
size=10 take sized "$sum" "$base/inbox/A.zip"
check test "$rc" = 0

[ "$fail" = 0 ] && echo "hermit-install-xcode-tests: ok"
exit $fail
