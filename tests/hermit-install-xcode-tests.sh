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
# Review (after #27/#28): Xcode from a .dmg or .zip went through install_app and
# xcode_first_launch: copied into /Applications (which the admin user can write), then root ran
# xcodebuild from there. Now every Xcode (.xip, .dmg, .zip) goes to hermit-xcode-root.sh: root's
# own copy (take_input) or the app root unpacked, checked and first launched in root's stage.
check_case() { case=$1; shift; check "$@"; }
check_case no-first-launch test "$(grep -c '^xcode_first_launch()\|xcodebuild -license\|xcodebuild -runFirstLaunch' "$1")" = 0
check_case no-intel-runnable test "$(grep -c '^intel_runnable()' "$1")" = 0
grep -q '^xcode_root()' "$base/part.sh" || { echo "FAIL: no xcode_root in the sh-testable part"; exit 1; }
grep -q '^is_xcode()' "$base/part.sh" || { echo "FAIL: no is_xcode in the sh-testable part"; exit 1; }
# The zsh part sends each Xcode there: from a folder (an opened .dmg or an unpacked .zip) and a .xip.
check_case routes-dir grep -q 'is_xcode "\$a"' "$1"
check_case routes-xip grep -q '\*\.xip) *xcode_root "\$x"' "$1"

mkdir -p "$base/bin" "$base/work/Xcode.app/Contents"
printf '#!/bin/sh\ncase "$2" in *Identifier*) echo "$BUNDLE_ID" ;; esac\n' > "$base/PlistBuddy"; chmod +x "$base/PlistBuddy"
# The root script hermitd sends: logs its name, arguments and what it inherited, prints its XCODE line.
root_sh=$(cat <<EOF
printf '%s\n' "\$0 \$*" >> '$base/root.log'
printf '%s\n' "env=\${SECRET-none} path=\$PATH" >> '$base/root.log'
[ ! -e '$base/root.fail' ] || { echo "ERROR Xcode.app is not signed by Apple" >&2; exit 1; }
printf 'XCODE /Applications/%s\n' "\${1##*/}"
EOF
)

# xroot <case> <licence> [VAR=value...]: runs xcode_root, prints the app it reports.
xroot() {
    case=$1; licence=$2; shift 2
    : > "$base/root.log"
    out=$(env SECRET=leak HERMIT_XCODE_ROOT_SH="$root_sh" HERMIT_USER=wsm HERMIT_JOB=7 WSM_XCODE_LICENSE="$licence" "$@" \
          sh -c '. "$0"; xcode_root "$1" && echo "APPVAR=$xcode_app"' "$base/part.sh" "$base/work/Xcode.app" 2>&1)
    rc=$?
}
xroot accept accept
check test "$rc" = 0
check grep -qx "hermit-xcode-root.sh $base/work/Xcode.app 7 wsm accept" "$base/root.log"
check grep -qx 'env=none path=/usr/bin:/bin:/usr/sbin:/sbin' "$base/root.log"   # env -i, a system PATH
check grep -qx 'XCODE /Applications/Xcode.app' <<< "$out"
check grep -qx 'APPVAR=/Applications/Xcode.app' <<< "$out"
xroot no-licence ""
check grep -qx "hermit-xcode-root.sh $base/work/Xcode.app 7 wsm no" "$base/root.log"
touch "$base/root.fail"
xroot refused accept
check test "$rc" != 0
check grep -q '^ERROR Xcode.app is not signed by Apple' <<< "$out"
check test "$(grep -c '^XCODE\|^APPVAR' <<< "$out")" = 0
rm -f "$base/root.fail"
xroot no-script accept HERMIT_XCODE_ROOT_SH=
check test "$rc" != 0
check test ! -s "$base/root.log"
check grep -q '^ERROR ' <<< "$out"

# host_gone (P7-S1): the host's ssh timeout closes the script's stdout/stderr while it runs. The
# next write must not kill the script (SIGPIPE) before root's Xcode step has run.
case=host_gone; : > "$base/root.log"
HERMIT_XCODE_ROOT_SH="$root_sh" HERMIT_JOB=7 WSM_XCODE_LICENSE=accept sh -c '
    (trap "" PIPE; while printf x >&2 2>/dev/null; do :; done)
    . "$0"; echo "STAGE still here" >&2; xcode_root "$1"' "$base/part.sh" "$base/work/Xcode.app" 2>&1 | true
check grep -qx "hermit-xcode-root.sh $base/work/Xcode.app 7 wsm accept" "$base/root.log"

# is_xcode: Apple's Xcode by its bundle id, nothing else.
export WSM_PLISTBUDDY=$base/PlistBuddy
case=is-xcode; BUNDLE_ID=com.apple.dt.Xcode sh -c '. "$0"; is_xcode "$1"' "$base/part.sh" "$base/work/Xcode.app"
check test "$?" = 0
case=not-xcode; BUNDLE_ID=com.example.Xcode sh -c '. "$0"; is_xcode "$1"' "$base/part.sh" "$base/work/Xcode.app"
check test "$?" = 1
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
