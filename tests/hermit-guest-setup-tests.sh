#!/bin/bash
# Runs the guest setup script (P2 C2) with sh under HERMIT_TEST_ROOT, with a stand-in for sudo, twice.
# $1: the stdin file the host would send (hermit_guest_setup_tests writes it), $2: a second one.
set -u
first=$1
second=$2
base=$(mktemp -d /tmp/hermit-guest-setup-tests.XXXXXXXX)
cleanup() {
    case "$base" in /tmp/hermit-guest-setup-tests.*) rm -rf -- "$base" ;; *) exit 1 ;; esac
}
trap cleanup EXIT
# HERMIT_SUDO: a two-word prefix like the real "sudo -n" (alpha T2: IFS=, once split it wrongly).
export HERMIT_TEST_ROOT=$base HERMIT_SUDO="env --" HOME=/home MSYS=winsymlinks:native   # Git Bash: real symlinks
mkdir -p "$base/Volumes/Installer" "$base/home"
ln -s /elsewhere "$base/Volumes/X"
ln -s /Users/wsm/Windows/Q "$base/Volumes/Macintosh HD"   # not a letter link: kept
fail=0
check() { "$@" || { echo "FAIL: $*"; fail=1; }; }
# networksetup stub: one enabled service with a space in its name, one disabled; logs every call.
mkdir -p "$base/bin"
cat > "$base/bin/networksetup" <<'EOF'
#!/bin/sh
printf '%s|' "$@" >> "$HERMIT_NS_LOG"; echo >> "$HERMIT_NS_LOG"
[ "$1" = -listallnetworkservices ] && printf '%s\n' 'An asterisk (*) denotes that a network service is disabled.' 'USB LAN' '*Wi-Fi'
[ "$1" = -setproxybypassdomains ] && [ -n "${HERMIT_NS_FAIL_BYPASS-}" ] && exit 1
exit 0
EOF
chmod +x "$base/bin/networksetup"
export PATH="$base/bin:$PATH" HERMIT_NS_LOG="$base/ns.log"
: > "$base/ns.log"
# P4 E3: git may be the Command Line Tools stub (it opens an install dialog): the setup never calls it.
printf '#!/bin/sh\ntouch "%s/git-called"\nexit 99\n' "$base" > "$base/bin/git"
chmod +x "$base/bin/git"
# hmt-raise.app's build tools (macOS only): osacompile logs each build and fails on request.
cat > "$base/bin/osacompile" <<'STUB'
#!/bin/sh
echo build >> "$HERMIT_TEST_ROOT/osacompile.log"
[ -z "${HERMIT_OSA_FAIL-}" ] || exit 1
while [ $# -gt 1 ] && [ "$1" != -o ]; do shift; done
mkdir -p "$2/Contents/Resources" && touch "$2/Contents/Info.plist"
STUB
printf '#!/bin/sh\nexit 0\n' > "$base/bin/plutil"
printf '#!/bin/sh\nexit 0\n' > "$base/bin/codesign"
chmod +x "$base/bin/osacompile" "$base/bin/plutil" "$base/bin/codesign"
# The user's own ~/.gitconfig: kept byte for byte around Hermit's block.
printf '[user]\n\tname = Someone\n[credential]\n\thelper = osxkeychain\n' > "$base/home/.gitconfig"
cp "$base/home/.gitconfig" "$base/gitconfig.orig"

# First run: shares C, D and the folder share "proj b"; Git credential sharing on.
sh -s < "$first" > "$base/out1" 2>&1 || { echo "FAIL first run:"; cat "$base/out1"; fail=1; }
check test -x "$base/usr/local/hermit/bin/git-credential-hermit"
check grep -qx 'port=17521' "$base/usr/local/hermit/bin/git-credential-hermit"
check test "$(cat "$base/home/.gitconfig")" = "$(cat "$base/gitconfig.orig"; printf '# >>> hermit >>>\n[credential]\n\thelper =\n\thelper = /usr/local/hermit/bin/git-credential-hermit\n# <<< hermit <<<')"
# Run again: still exactly one block.
sh -s < "$first" > /dev/null 2>&1 || { echo "FAIL first run again"; fail=1; }
check test "$(grep -c '^# >>> hermit >>>$' "$base/home/.gitconfig")" = 1
check test "$(grep -c 'git-credential-hermit' "$base/home/.gitconfig")" = 1
# hmt-raise.app: built once with its script inside; an unchanged script is not built again (macOS
# ties the Accessibility permission to that build). A failed build only warns.
raise_app=$base/usr/local/hermit/libexec/hmt-raise.app
check grep -q '^// hmt-raise:' "$raise_app/Contents/Resources/hmt-raise.js"
check test "$(wc -l < "$base/osacompile.log")" = 1
rm -rf "$raise_app"
HERMIT_OSA_FAIL=1 sh -s < "$first" > "$base/out-osa" 2>&1 || { echo "FAIL: a failed hmt-raise build failed the setup"; fail=1; }
check grep -q 'warning: hmt-raise was not built' "$base/out-osa"
check test ! -e "$raise_app"
sh -s < "$first" > /dev/null 2>&1 || { echo "FAIL first run after the failed build"; fail=1; }
check test -f "$raise_app/Contents/Resources/hmt-raise.js"
check test "$(readlink "$base/Volumes/C")" = /Users/wsm/Windows/C
check test "$(readlink "$base/Volumes/D")" = /Users/wsm/Windows/D
check test "$(readlink "$base/Volumes/proj b")" = "/Users/wsm/Windows/proj b"
check test "$(readlink "$base/Volumes/.dot")" = /Users/wsm/Windows/.dot
check grep -qxF "proj b	H:\\Code\\proj b" "$base/usr/local/hermit/shares"
check test -x "$base/usr/local/hermit/bin/hmtpath"
check test -x "$base/usr/local/hermit/bin/hmt-sim"
check grep -q '^# hmt-sim (P7)' "$base/usr/local/hermit/bin/hmt-sim"
check test -x "$base/usr/local/hermit/interop/hermit-interop"
check grep -qx 'port=17521' "$base/usr/local/hermit/interop/hermit-interop"
check test "$(readlink "$base/usr/local/hermit/interop/code")" = hermit-interop
check test "$(readlink "$base/usr/local/hermit/interop/explorer.exe")" = hermit-interop
check test "$(cat "$base/etc/paths.d/hermit")" = "$(printf '/usr/local/hermit/bin\n/usr/local/hermit/interop')"
check test -x "$base/usr/local/hermit/libexec/hermit-boot.sh"
# Real files, not links (a link named like its target would loop).
check test ! -L "$base/usr/local/hermit/bin/hmtpath" -a ! -L "$base/usr/local/hermit/bin/hmt-sim"
check test -d "$base/home/Library/Caches/Hermit"
check grep -q com.hermit.boot "$base/Library/LaunchDaemons/com.hermit.boot.plist"
check test "$(cat "$base/home/.hermit/interop-token")" = 0123456789abcdef0123456789abcdef
check test "$(cat "$base/Library/Hermit/hermit-guest-version")" = v-test
# The host proxy on the enabled service only; *.corp reaches networksetup unexpanded.
# The bypass list keeps 10.0.2.2 first and macOS's defaults last (A2-7 M1).
check grep -qxF -- '-setwebproxy|USB LAN|10.0.2.2|3128|' "$base/ns.log"
check grep -qxF -- '-setsecurewebproxy|USB LAN|10.0.2.2|3128|' "$base/ns.log"
check grep -qxF -- '-setautoproxystate|USB LAN|off|' "$base/ns.log"
check grep -qxF -- '-setproxybypassdomains|USB LAN|10.0.2.2|*.corp|10.*|*.local|169.254/16|' "$base/ns.log"
# The bypass list is set before any proxy is turned on: a WebDAV mount that sees the proxy without
# 10.0.2.2 in the list keeps sending the share URL (with its token) to the proxy (A2-7 M1 T2).
line_of() { grep -n -F -- "$1" "$base/ns.log" | head -n 1 | cut -d: -f1; }
check test "$(line_of '-setproxybypassdomains|USB LAN|')" -lt "$(line_of '-setwebproxy|USB LAN|')"
check test "$(line_of '-setproxybypassdomains|USB LAN|')" -lt "$(line_of '-setsecurewebproxy|USB LAN|')"
check test "$(grep -c 'Wi-Fi' "$base/ns.log")" = 0
check test -e "$base/usr/local/hermit/proxy"
# G2 (fail closed): the bypass list fails for a service, so its proxy stays off. A proxy on without
# 10.0.2.2 in the list sends the share token to the proxy (A2-7 M1).
: > "$base/ns.log"
HERMIT_NS_FAIL_BYPASS=1 sh -s < "$first" > "$base/out1b" 2>&1 || { echo "FAIL bypass-failure run:"; cat "$base/out1b"; fail=1; }
check grep -qF -- '-setproxybypassdomains|USB LAN|' "$base/ns.log"
check test "$(grep -c -e '^-setwebproxy|' -e '^-setsecurewebproxy|' -e '^-setautoproxyurl|' "$base/ns.log")" = 0
check grep -qF 'bypass list not set for USB LAN' "$base/out1b"

# Second run: share C only, interop shims off PATH. D and "proj b" go; nothing else in /Volumes changes.
# No proxy now: only what Hermit set is turned off, macOS's default bypass list is back, and the marker goes.
: > "$base/ns.log"
sh -s < "$second" > "$base/out2" 2>&1 || { echo "FAIL second run:"; cat "$base/out2"; fail=1; }
# Git credential sharing off: the helper and the block go; the user's file is as it was.
check cmp -s "$base/home/.gitconfig" "$base/gitconfig.orig"
check test ! -e "$base/usr/local/hermit/bin/git-credential-hermit"
check test ! -e "$base/git-called"
check grep -qxF -- '-setwebproxystate|USB LAN|off|' "$base/ns.log"
check grep -qxF -- '-setsecurewebproxystate|USB LAN|off|' "$base/ns.log"
check grep -qxF -- '-setproxybypassdomains|USB LAN|*.local|169.254/16|' "$base/ns.log"
check test ! -e "$base/usr/local/hermit/proxy"
# proxy_untouched_without_host_proxy: no proxy and no marker, so networksetup is not called.
: > "$base/ns.log"
sh -s < "$second" > /dev/null 2>&1 || { echo "FAIL third run"; fail=1; }
check test ! -s "$base/ns.log"
check test "$(readlink "$base/Volumes/C")" = /Users/wsm/Windows/C
check test ! -e "$base/Volumes/D" -a ! -L "$base/Volumes/D"
check test ! -e "$base/Volumes/proj b" -a ! -L "$base/Volumes/proj b"
check test ! -e "$base/Volumes/.dot" -a ! -L "$base/Volumes/.dot"                  # L3: dot names too
check test "$(cat "$base/usr/local/hermit/shares")" = "$(printf 'C\tC:\\')"
check test -d "$base/Volumes/Installer"
check test "$(readlink "$base/Volumes/X")" = /elsewhere
check test "$(readlink "$base/Volumes/Macintosh HD")" = /Users/wsm/Windows/Q
check test "$(cat "$base/etc/paths.d/hermit")" = /usr/local/hermit/bin
check test -x "$base/usr/local/hermit/bin/hmtpath" -a ! -L "$base/usr/local/hermit/bin/hmtpath"

# 0.3.3 (review H-27.1): hermitd runs the root part as root and the user part as the user. The
# root part never touches the user's home (root writing there follows the user's links); the user
# part never calls sudo.
rm -rf "$base/home/.hermit" "$base/home/Library"; cp "$base/gitconfig.orig" "$base/home/.gitconfig"
printf '#!/bin/sh\necho "$*" >> "%s/nosudo.log"\nexit 1\n' "$base" > "$base/bin/nosudo"; chmod +x "$base/bin/nosudo"
{ echo "HERMIT_SETUP_PART=root"; cat "$first"; } | sh -s > "$base/outr" 2>&1 || { echo "FAIL root part:"; cat "$base/outr"; fail=1; }
check test ! -e "$base/home/.hermit" -a ! -e "$base/home/Library"
check cmp -s "$base/home/.gitconfig" "$base/gitconfig.orig"
check test -x "$base/usr/local/hermit/bin/git-credential-hermit"   # the helper is root's
{ echo "HERMIT_SETUP_PART=user"; cat "$first"; } | HERMIT_SUDO="$base/bin/nosudo" sh -s > "$base/outu" 2>&1 ||
    { echo "FAIL user part:"; cat "$base/outu"; fail=1; }
check test ! -e "$base/nosudo.log"
check test "$(cat "$base/home/.hermit/interop-token")" = 0123456789abcdef0123456789abcdef
check test -d "$base/home/Library/Caches/Hermit"
check test "$(grep -c '^# >>> hermit >>>$' "$base/home/.gitconfig")" = 1

# A bad token stops the script before it changes anything.
rm -rf "$base/usr"
sed 's/^HERMIT_TOKEN=.*/HERMIT_TOKEN=nothex/' "$first" | sh -s > /dev/null 2>&1 && { echo "FAIL: bad token accepted"; fail=1; }
check test ! -e "$base/usr"

[ $fail -eq 0 ] && echo "hermit-guest-setup-tests: ok"
exit $fail
