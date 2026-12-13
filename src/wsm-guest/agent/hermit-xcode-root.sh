#!/bin/sh
# Hermit 0.3.2 (security review M-28.1, M-28.5): installs Xcode as root. hermitd sends this text
# with wsm-install.sh (HERMIT_XCODE_ROOT_SH), which runs as root and starts it with /bin/sh under
# "env -i" with a system PATH (xcode_root), so root never runs a file or a shell start-up file the
# macOS user can change.
#
#   sh -c "$script" hermit-xcode-root.sh <Xcode .xip | Xcode.app> <job> <user> <accept|no>
#
# The input is root's own: its copy of the user's .xip (take_input), or the Xcode.app root found
# in an opened .dmg or an unpacked .zip in its own work folder.
# Root unpacks the .xip (or copies the app) into a root-only stage folder, checks the whole bundle against
# Apple's signature there (codesign --deep), runs xcodebuild's licence and first-launch steps from
# there, and moves Xcode into /Applications (which admins can write) only as the last step. Nothing
# root runs comes from a path the user can write.
# Output: STAGE/ERROR lines on stderr. Exit 0 when /Applications/<name>.app is in place.
set -u
src=${1-} job=${2-} user=${3-} licence=${4-}
apps=${HERMIT_APPS_DIR:-/Applications}                   # tests set these three; "env -i" clears them
stage_root=${HERMIT_STAGE_ROOT:-/Library/Hermit/xcode-stage}
plistbuddy=${HERMIT_PLISTBUDDY:-/usr/libexec/PlistBuddy}
stage=
stage() { echo "STAGE $*" >&2; }
# Removes only this job's own stage folder.
drop_stage() { case $stage in "$stage_root"/[0-9]*) rm -rf "$stage" ;; esac; }
fail() { echo "ERROR $*" >&2; drop_stage; exit 1; }
case $job in ''|*[!0-9]*) fail "bad job number" ;; esac
case $user in ''|*[!a-z0-9_]*) fail "bad user name" ;; esac
case $src in
    *.xip) [ -f "$src" ] && [ ! -L "$src" ] || fail "the .xip is missing" ;;
    *.app) [ -d "$src" ] && [ ! -L "$src" ] || fail "the app is missing" ;;
    *) fail "not a .xip or an app: $src" ;;
esac

# The stage: its parent (/Library/Hermit) root-owned and writable only by root, the stage root
# root:wheel mode 700; neither may be a link.
parent=${stage_root%/*}
[ -L "$parent" ] || [ -L "$stage_root" ] && fail "the Xcode stage folder is a link"
[ -d "$parent" ] || { (umask 022 && mkdir -p "$parent") && chown root:wheel "$parent"; } || fail "couldn't make $parent"
case $(stat -f '%Su %Lp' "$parent" 2>/dev/null) in
    "root "[0-7][0145][0145]) ;;
    *) fail "$parent must belong to root and be writable only by root" ;;
esac
(umask 077 && mkdir -p "$stage_root") && chown root:wheel "$stage_root" && chmod 700 "$stage_root" ||
    fail "couldn't secure $stage_root"
stage=$stage_root/$job
rm -rf "$stage"
(umask 077 && mkdir "$stage") || fail "couldn't make $stage"

case $src in
    *.xip) stage "Unpacking ${src##*/} (this can take a while)"
           (cd "$stage" && xip --expand "$src" >/dev/null) || fail "the archive couldn't be unpacked" ;;
    *)     stage "Copying ${src##*/} (this can take a while)"
           ditto "$src" "$stage/${src##*/}" || fail "${src##*/} couldn't be copied" ;;
esac
set -- "$stage"/*.app
[ $# = 1 ] && [ -d "$1" ] || fail "the archive does not hold one app"
app=$1 name=${1##*/}
[ "$("$plistbuddy" -c 'Print :CFBundleIdentifier' "$app/Contents/Info.plist" 2>/dev/null)" = com.apple.dt.Xcode ] ||
    fail "${name%.app} is not Xcode"
exe=$("$plistbuddy" -c 'Print :CFBundleExecutable' "$app/Contents/Info.plist" 2>/dev/null)
archs=$(lipo -archs "$app/Contents/MacOS/$exe" 2>/dev/null)
case $archs in ''|*x86_64*) ;; *) fail "$name is built only for Apple silicon Macs ($archs) and can't run in Hermit" ;; esac
chown -R root:wheel "$app" || fail "couldn't make $name owned by root"
stage "Checking Apple's signature of ${name%.app} (this can take a while)"
codesign --verify --deep --strict --test-requirement='=anchor apple' "$app" >/dev/null 2>&1 ||
    fail "$name is not signed by Apple, or it changed after it was unpacked"

dev=$app/Contents/Developer
stage "Preparing Xcode for its first launch"
if [ "$licence" = accept ]; then   # owner decision Q-P4-2: accepted silently, as upstream WSM does
    "$dev/usr/bin/xcodebuild" -license accept >/dev/null 2>&1
    "$dev/usr/bin/xcodebuild" -runFirstLaunch >/dev/null 2>&1 || true
fi
rm -rf "$apps/$name"
mv "$app" "$apps/$name" || fail "couldn't move $name into $apps"
drop_stage
xcode-select -s "$apps/$name/Contents/Developer" >/dev/null 2>&1
DevToolsSecurity -enable >/dev/null 2>&1
dseditgroup -o edit -a "$user" -t user _developer >/dev/null 2>&1
[ "$licence" = accept ] || stage "Xcode is installed. Open it once in macOS to accept its licence."
printf 'XCODE %s\n' "$apps/$name"
exit 0
