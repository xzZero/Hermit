#!/bin/sh
# Hermit guest helpers (P2 C2). hermitd runs this twice with "sh -s" (0.3.3, review H-27.1): the
# root part as root over its privileged login, then the user part as the runtime user, so root
# never writes into the user's home (it would follow the user's links). The host sends
# the variables below, the payload functions and then this script on stdin, so no secret is in
# any command line. Idempotent: running it again only updates what changed.
#
# From the host (guest_setup.hpp):
#   HERMIT_SHARES         the share table, "name<TAB>Windows root" per line; empty removes every link
#   HERMIT_APPEND_PATH    "false" leaves the interop shims off PATH ([interop] appendWindowsPath)
#   HERMIT_TOKEN          the interop token (32 hex), stored in ~/.hermit/interop-token, mode 600
#   HERMIT_API_PORT       hermitd's API port, for the interop shim
#   HERMIT_VERSION        written to /Library/Hermit/hermit-guest-version when everything is done
#   HERMIT_PROXY_HTTP, HERMIT_PROXY_HTTPS   "host:port" for the system web and secure web proxy
#   HERMIT_PROXY_BYPASS   comma list of host patterns;  HERMIT_PROXY_PAC   automatic proxy URL
#                        (all empty: no proxy. [proxy] in .hermitconfig; the host's proxy by default)
#   HERMIT_GIT_CREDENTIALS "true": the Git credential helper and its ~/.gitconfig block (P4 E3,
#                        [interop] gitCredentials); anything else removes both
#   hermit_payload_hmtpath, hermit_payload_sim, hermit_payload_interop, hermit_payload_boot, hermit_payload_plist,
#   hermit_payload_git_credential, hermit_payload_raise
#                        functions that print the files to install
#   HERMIT_SETUP_PART     "root" (system files), "user" (the files in the user's home: cache
#                        folder, interop token, ~/.gitconfig block); unset: both (host tests)
# Host tests only: HERMIT_TEST_ROOT prefixes every absolute path, and HERMIT_SUDO replaces "sudo -n".
set -u
root=${HERMIT_TEST_ROOT-}
sudo=${HERMIT_SUDO-sudo -n}
part=${HERMIT_SETUP_PART-all}
mounts=/Users/wsm/Windows   # where the WebDAV share is mounted; each share is a folder in it
bin=$root/usr/local/hermit/bin
shims=$root/usr/local/hermit/interop
libexec=$root/usr/local/hermit/libexec

case ${HERMIT_TOKEN-} in ????????????????????????????????) ;; *) echo "hermit-guest-setup: bad token" >&2; exit 2 ;; esac
case ${HERMIT_TOKEN} in *[!0-9a-f]*) echo "hermit-guest-setup: bad token" >&2; exit 2 ;; esac
case ${HERMIT_API_PORT-} in ''|*[!0-9]*) echo "hermit-guest-setup: bad port" >&2; exit 2 ;; esac

tmp=$(mktemp -d "${TMPDIR:-/tmp}/hermit-setup.XXXXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT

# install <payload function> <destination> <mode>: root-owned unless under HERMIT_TEST_ROOT.
install_payload() {
    "$1" > "$tmp/file" || return 1
    $sudo cp "$tmp/file" "$2" && $sudo chmod "$3" "$2" || return 1
    [ -n "$root" ] || $sudo chown root:wheel "$2"
}

git_helper=/usr/local/hermit/bin/git-credential-hermit
if [ "$part" != user ]; then
$sudo mkdir -p "$bin" "$shims" "$libexec" "$root/etc/paths.d" "$root/Library/Hermit" "$root/Library/LaunchDaemons" || exit 1

install_payload hermit_payload_hmtpath "$bin/hmtpath" 755 || exit 1
install_payload hermit_payload_sim "$bin/hmt-sim" 755 || exit 1   # P7-A: the iOS Simulator helper

# The interop shim: one file, called through links named after the Windows programs.
hermit_payload_interop_port() { hermit_payload_interop | sed "s/@HERMIT_API_PORT@/$HERMIT_API_PORT/g"; }
install_payload hermit_payload_interop_port "$shims/hermit-interop" 755 || exit 1
for name in code code.exe explorer.exe; do
    $sudo ln -sfn hermit-interop "$shims/$name" || exit 1
done

hermit_payload_paths() {
    echo /usr/local/hermit/bin
    [ "${HERMIT_APPEND_PATH-true}" = false ] || echo /usr/local/hermit/interop
}
install_payload hermit_payload_paths "$root/etc/paths.d/hermit" 644 || exit 1

# Boot hook: runs /etc/hermit.conf's boot.command as root at the next boot.
install_payload hermit_payload_boot "$libexec/hermit-boot.sh" 755 || exit 1
install_payload hermit_payload_plist "$root/Library/LaunchDaemons/com.hermit.boot.plist" 644 || exit 1

# hmt-raise.app: raises a stacked window by its number through Accessibility (hmt-raise.js). An
# applet started by LaunchServices, so the user allows Accessibility for hmt-raise itself. It is
# rebuilt only when its script changed: macOS ties that permission to this exact build. Without
# osacompile it only warns; hermitd then raises the app as before.
raise_app=$libexec/hmt-raise.app
hermit_payload_raise > "$tmp/hmt-raise.js" || exit 1
if ! cmp -s "$tmp/hmt-raise.js" "$raise_app/Contents/Resources/hmt-raise.js"; then
    (
    osacompile -l JavaScript -o "$tmp/hmt-raise.app" "$tmp/hmt-raise.js" &&
    plist=$tmp/hmt-raise.app/Contents/Info.plist &&
    plutil -replace CFBundleIdentifier -string com.hermit.hmt-raise "$plist" &&
    plutil -replace LSUIElement -bool true "$plist" &&
    cp "$tmp/hmt-raise.js" "$tmp/hmt-raise.app/Contents/Resources/hmt-raise.js" &&
    codesign -f -s - "$tmp/hmt-raise.app" &&
    $sudo rm -rf "$raise_app" && $sudo cp -R "$tmp/hmt-raise.app" "$raise_app" &&
    { [ -n "$root" ] || $sudo chown -R root:wheel "$raise_app"; } &&
    # One start now, in the background: the first start of a new app can be slow (49 s once on a busy
    # Tahoe guest), longer than hermitd waits. Its old request is stale, so nothing is raised.
    { [ -n "$root" ] || $sudo /bin/launchctl asuser "$(id -u)" $sudo -u "$(id -un)" /usr/bin/open -g "$raise_app" & }
    ) > "$tmp/raise.log" 2>&1 || { echo "hermit-guest-setup: warning: hmt-raise was not built" >&2; cat "$tmp/raise.log" >&2; }
fi

# The share table for hmtpath ("name<TAB>Windows root" per line).
hermit_payload_shares() { printf '%s' "${HERMIT_SHARES-}"; }
install_payload hermit_payload_shares "$root/usr/local/hermit/shares" 644 || exit 1

# /Volumes/<name> -> /Users/wsm/Windows/<name> for each share. Only links named like the share
# folder they point to are created, replaced or removed; anything else in /Volumes stays (G5).
names=$(printf '%s' "${HERMIT_SHARES-}" | cut -f1)
for path in "$root"/Volumes/* "$root"/Volumes/.[!.]* "$root"/Volumes/..?*; do   # dot names too (L3)
    [ -L "$path" ] || continue   # also skips an unmatched pattern
    name=${path##*/}
    [ "$(readlink "$path")" = "$mounts/$name" ] || continue
    printf '%s\n' "$names" | grep -Fxq -- "$name" && continue
    $sudo rm -f "$path"
done
printf '%s\n' "$names" | while IFS= read -r name; do
    [ -n "$name" ] || continue
    link=$root/Volumes/$name
    if [ -e "$link" ] || [ -L "$link" ]; then
        [ -L "$link" ] || continue   # a real volume with the same name: leave it
        [ "$(readlink "$link")" = "$mounts/$name" ] || continue
    fi
    $sudo ln -sfn "$mounts/$name" "$link" || exit 1
done || exit 1

# The Git credential helper (P4 E3, its ~/.gitconfig block is the user part's).
if [ "${HERMIT_GIT_CREDENTIALS-}" = true ]; then
    hermit_payload_git_credential_port() { hermit_payload_git_credential | sed "s/@HERMIT_API_PORT@/$HERMIT_API_PORT/g"; }
    install_payload hermit_payload_git_credential_port "$root$git_helper" 755 ||
        echo "hermit-guest-setup: warning: Git credential helper not installed" >&2
else
    $sudo rm -f "$root$git_helper"
fi
fi   # root part

if [ "$part" != root ]; then
# The host's scratch folder in the guest.
mkdir -p "$root$HOME/Library/Caches/Hermit" || exit 1

# The guest's interop token: readable by the runtime user only.
mkdir -p "$root$HOME/.hermit" && chmod 700 "$root$HOME/.hermit" || exit 1
(umask 077 && printf '%s\n' "$HERMIT_TOKEN" > "$root$HOME/.hermit/interop-token") || exit 1

# Git credential sharing (P4 E3), off by default. On: the helper is installed and ~/.gitconfig
# ends with exactly one marked block naming it (by full path: a non-login ssh PATH lacks
# /usr/local/hermit/bin). The block's empty "helper =" first clears the helpers set before it
# (Apple's Git sets osxkeychain), so a credential from Windows is not stored again in the guest's
# keychain. Off: the helper and the block go, and the rest of the file stays as it was. Written
# as text: git is never called here (it may be the Command Line Tools stub, which opens an
# install dialog). A failure here only warns (in a subshell): nothing else depends on it.
(
gitconfig=$root$HOME/.gitconfig
if [ -f "$gitconfig" ] && grep -q '^# >>> hermit >>>$' "$gitconfig"; then
    awk '/^# >>> hermit >>>$/ { skip = 1 } !skip { print } /^# <<< hermit <<<$/ { skip = 0 }' "$gitconfig" > "$tmp/gitconfig" || exit 1
    if [ -s "$tmp/gitconfig" ]; then cat "$tmp/gitconfig" > "$gitconfig" || exit 1
    else rm -f "$gitconfig"; fi   # the block was all of it: Hermit made the file
fi
if [ "${HERMIT_GIT_CREDENTIALS-}" = true ]; then
    # shortcut: a file without a final newline gets one and keeps it when the block goes again;
    # record the original ending if a user reports the extra newline.
    if [ -s "$gitconfig" ] && [ -n "$(tail -c 1 "$gitconfig")" ]; then echo >> "$gitconfig" || exit 1; fi
    printf '# >>> hermit >>>\n[credential]\n\thelper =\n\thelper = %s\n# <<< hermit <<<\n' "$git_helper" >> "$gitconfig" || exit 1
fi
) || echo "hermit-guest-setup: warning: Git credential sharing was not fully set" >&2
fi   # user part

[ "$part" != user ] || { echo "hermit-guest-setup: done"; exit 0; }

# The system proxy follows the host (P4 E2's design): every enabled network service gets the web,
# secure web and automatic proxy and the bypass list. The marker records that Hermit set them, so
# with no proxy only a proxy Hermit set is turned off; a proxy the user set in macOS stays.
# Failures here only warn: nothing else in the setup depends on the proxy.
proxy_marker=$root/usr/local/hermit/proxy
proxy_bypass_defaults='*.local,169.254/16'   # macOS's own bypass list for a new service
proxy_services() { $sudo networksetup -listallnetworkservices 2>/dev/null | sed 1d | grep -v '^\*'; }
if [ -n "${HERMIT_PROXY_HTTP-}${HERMIT_PROXY_HTTPS-}${HERMIT_PROXY_PAC-}" ]; then
    proxy_services | while IFS= read -r svc; do
        [ -n "$svc" ] || continue
        # set -f: a pattern such as *.corp must reach networksetup as it is, not as a file list.
        # IFS back to default before $sudo ("sudo -n") is split (alpha T2).
        # The host list (10.0.2.2 first) plus macOS's defaults, which "Empty" would drop (A2-7 M1).
        # Before any proxy goes on: a share request made while a proxy is on without 10.0.2.2 in
        # the list goes to the proxy with the share token, and the mount dies (A2-7 M1 T2).
        # Fail closed: without the list this service gets no proxy at all (G2).
        (set -f; IFS=,; set -- ${HERMIT_PROXY_BYPASS-} $proxy_bypass_defaults; unset IFS
         $sudo networksetup -setproxybypassdomains "$svc" "$@") ||
            { echo "hermit-guest-setup: warning: bypass list not set for $svc; its proxy is not set" >&2; continue; }
        if [ -n "${HERMIT_PROXY_HTTP-}" ]; then
            $sudo networksetup -setwebproxy "$svc" "${HERMIT_PROXY_HTTP%:*}" "${HERMIT_PROXY_HTTP##*:}"
        else $sudo networksetup -setwebproxystate "$svc" off; fi
        if [ -n "${HERMIT_PROXY_HTTPS-}" ]; then
            $sudo networksetup -setsecurewebproxy "$svc" "${HERMIT_PROXY_HTTPS%:*}" "${HERMIT_PROXY_HTTPS##*:}"
        else $sudo networksetup -setsecurewebproxystate "$svc" off; fi
        if [ -n "${HERMIT_PROXY_PAC-}" ]; then $sudo networksetup -setautoproxyurl "$svc" "$HERMIT_PROXY_PAC"
        else $sudo networksetup -setautoproxystate "$svc" off; fi
    done || echo "hermit-guest-setup: warning: the proxy was not fully set" >&2
    $sudo touch "$proxy_marker" || echo "hermit-guest-setup: warning: proxy marker not written" >&2
elif [ -e "$proxy_marker" ]; then
    proxy_services | while IFS= read -r svc; do
        [ -n "$svc" ] || continue
        $sudo networksetup -setwebproxystate "$svc" off
        $sudo networksetup -setsecurewebproxystate "$svc" off
        $sudo networksetup -setautoproxystate "$svc" off
        (set -f; IFS=,; set -- $proxy_bypass_defaults; unset IFS
         $sudo networksetup -setproxybypassdomains "$svc" "$@")
    done || echo "hermit-guest-setup: warning: the proxy was not fully turned off" >&2
    $sudo rm -f "$proxy_marker"
fi

printf '%s\n' "${HERMIT_VERSION-}" > "$tmp/version"
$sudo cp "$tmp/version" "$root/Library/Hermit/hermit-guest-version" || exit 1
echo "hermit-guest-setup: done"
