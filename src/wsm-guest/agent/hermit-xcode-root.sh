#!/bin/sh
# Hermit 0.3.2 (security review M-28.1): the root part of installing Xcode from a .xip. The host
# sends this file on stdin to a root /bin/sh started under "env -i" with a system PATH
# (xcode_root_command in xcode_xip.hpp), so root never runs a file or a shell start-up file the
# macOS user can change. wsm-install.sh has already unpacked the .xip as the user.
#
#   sh -s -- <unpacked Xcode.app> <job> <user> <accept|no>
#
# The copy goes into a root-only folder in /Applications, is made root:wheel and must carry
# Apple's signature before root runs anything from it (xcode-select, the licence, first launch).
# Output: STAGE/ERROR lines on stderr. Exit 0 when /Applications/<name>.app is in place.
set -u
src=${1-} job=${2-} user=${3-} licence=${4-}
apps=${HERMIT_APPS_DIR:-/Applications}   # tests set HERMIT_APPS_DIR
tmp=
stage() { echo "STAGE $*" >&2; }
fail() { echo "ERROR $*" >&2; [ -n "$tmp" ] && rm -rf "$tmp"; exit 1; }
case $job in ''|*[!0-9]*) fail "bad job number" ;; esac
case $user in ''|*[!a-z0-9_]*) fail "bad user name" ;; esac
name=${src##*/}
case $name in .*) fail "not an app: $name" ;; ?*.app) ;; *) fail "not an app: $name" ;; esac
[ -d "$src" ] || fail "the unpacked $name is missing"

tmp=$apps/.hermit-xcode-$job
rm -rf "$tmp"
(umask 077 && mkdir "$tmp") || fail "couldn't prepare $apps"
stage "Installing ${name%.app}"
ditto "$src" "$tmp/$name" || fail "couldn't copy $name"
chown -R root:wheel "$tmp/$name" || fail "couldn't make $name owned by root"
stage "Checking Apple's signature of ${name%.app}"
codesign --verify --strict --test-requirement='=anchor apple' "$tmp/$name" >/dev/null 2>&1 &&
    codesign --verify --strict --test-requirement='=anchor apple' "$tmp/$name/Contents/Developer/usr/bin/xcodebuild" >/dev/null 2>&1 ||
    fail "$name is not signed by Apple, or it changed after it was unpacked"
rm -rf "$apps/$name"
mv "$tmp/$name" "$apps/$name" || fail "couldn't move $name into $apps"
rmdir "$tmp"
tmp=
rm -rf "$src"

dev=$apps/$name/Contents/Developer
stage "Preparing Xcode for its first launch"
xcode-select -s "$dev" >/dev/null 2>&1
if [ "$licence" = accept ]; then   # owner decision Q-P4-2: accepted silently, as upstream WSM does
    "$dev/usr/bin/xcodebuild" -license accept >/dev/null 2>&1
    "$dev/usr/bin/xcodebuild" -runFirstLaunch >/dev/null 2>&1 || true
else
    stage "Xcode is installed. Open it once in macOS to accept its licence."
fi
DevToolsSecurity -enable >/dev/null 2>&1
dseditgroup -o edit -a "$user" -t user _developer >/dev/null 2>&1
exit 0
