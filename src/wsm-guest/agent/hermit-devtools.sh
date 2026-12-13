#!/bin/sh
# Hermit developer tools (P4 D1): the Xcode Command Line Tools and MacPorts (L-405: from 0.2.0
# MacPorts replaces Homebrew, which refuses Intel Macs). hermitd runs this as root (its privileged
# login, 0.3.2) with "sh -s"; the variables below come first on stdin (devtools.hpp).
#
#   HERMIT_ACCEPT_LICENSE   must be "yes": installing the Command Line Tools accepts Apple's
#                          "Xcode and Apple SDKs Agreement" (hmt --devtools --accept-license)
#   HERMIT_PORT_TEAM_ID     the signer team every MacPorts installer must show
#   HERMIT_PORT_PKG_URL_<major>, HERMIT_PORT_PKG_SHA256_<major>
#                          the pinned, signed MacPorts installer for each macOS major version
#   http_proxy, https_proxy, no_proxy (optional)   for curl and softwareupdate
#
# Output: "STAGE <text>" lines, "ERROR <text>" on failure, and on success a last line
# "DEVTOOLS clt=<version> port=<version>". Exit 2 no consent, 3 Command Line Tools, 4 MacPorts
# download, hash, signature or no pin for this macOS, 5 MacPorts install.
# git, clang and python3 are stubs until the tools exist; calling one opens a dialog in macOS and
# hangs, so this script never calls them (xcode-select -p shows no dialog).
# The MacPorts installer's postinstall runs "port selfupdate" (over rsync, as root): the base can
# move past the pinned installer through MacPorts' own signed update, and behind an HTTP-only proxy
# that step can fail or stall. This script runs it only when the ports tree is missing (L-408). A Homebrew already in
# /usr/local is left as it is.
# Host tests only: HERMIT_TEST_ROOT prefixes every absolute path, and HERMIT_SUDO replaces "sudo -n".
set -u
root=${HERMIT_TEST_ROOT-}
sudo=${HERMIT_SUDO-sudo -n}

stage() { printf 'STAGE %s\n' "$*"; }
die() { printf 'ERROR %s\n' "$2"; exit "$1"; }

[ "${HERMIT_ACCEPT_LICENSE-}" = yes ] || die 2 "Installing the developer tools needs --accept-license."

clt_git=$root/Library/Developer/CommandLineTools/usr/bin/git
if xcode-select -p >/dev/null 2>&1 && [ -x "$clt_git" ]; then
    stage "The Command Line Tools are installed."
else
    stage "Looking for the Command Line Tools in Software Update."
    # This marker makes softwareupdate list the Command Line Tools (as the CLT install dialog does).
    marker=$root/tmp/.com.apple.dt.CommandLineTools.installondemand.in-progress
    touch "$marker" || die 3 "Could not prepare the Command Line Tools install."
    # Labels look like "Command Line Tools for Xcode-16.4" up to macOS 15 and
    # "Command Line Tools for Xcode 26.6-26.6" on macOS 26 (L-407).
    label=$(softwareupdate -l 2>/dev/null | sed -n 's/^[* ]*Label: \(Command Line Tools for Xcode[- ][0-9.]*\(-[0-9.]*\)\{0,1\}\)$/\1/p' | sort -V | tail -n 1)
    if [ -z "$label" ]; then rm -f "$marker"; die 3 "Software Update offers no Command Line Tools."; fi
    stage "Installing $label (this accepts Apple's Xcode and Apple SDKs Agreement)."
    $sudo softwareupdate -i "$label" >/dev/null 2>&1
    rc=$?
    rm -f "$marker"
    [ "$rc" = 0 ] || die 3 "softwareupdate could not install $label (exit $rc)."
    [ -x "$clt_git" ] || die 3 "The Command Line Tools are still missing after the install."
fi

port=$root/opt/local/bin/port
if [ -x "$port" ]; then
    stage "MacPorts is installed."
else
    [ -n "${HERMIT_PORT_TEAM_ID-}" ] || die 4 "MacPorts' installer has no pinned signer; nothing was downloaded."
    macos=$(sw_vers -productVersion 2>/dev/null)
    major=${macos%%.*}
    case $major in
        '' | *[!0-9]*) die 4 "Could not read the macOS version (\"$macos\")." ;;
    esac
    # $major is digits only here, so the eval reads one of the pinned variables and nothing else.
    eval "url=\${HERMIT_PORT_PKG_URL_$major-} sha=\${HERMIT_PORT_PKG_SHA256_$major-}"
    [ -n "$url" ] && [ -n "$sha" ] || die 4 "Hermit pins no MacPorts installer for macOS $macos."
    tmp=$(mktemp -d "${TMPDIR:-/tmp}/hermit-port.XXXXXXXX") || die 4 "Could not make a temporary folder."
    trap 'rm -rf "$tmp"' EXIT
    pkg=$tmp/MacPorts.pkg
    stage "Downloading MacPorts for macOS $major."
    curl -fL --proto '=https' --proto-redir '=https' --connect-timeout 30 --max-time 1800 \
        --retry 3 -s -o "$pkg" "$url" || die 4 "Downloading MacPorts failed."
    sum=$(shasum -a 256 "$pkg" | cut -d' ' -f1)
    [ "$sum" = "$sha" ] || die 4 "MacPorts' installer has the wrong SHA-256 ($sum)."
    # The leaf certificate ("1. ...") must carry the pinned team ID; pkgutil also checks the chain.
    sig=$(pkgutil --check-signature "$pkg" 2>&1) || die 4 "pkgutil rejects MacPorts' installer signature."
    signer=$(printf '%s\n' "$sig" | sed -n 's/^ *1\. //p' | head -n 1)
    case $signer in
        *"($HERMIT_PORT_TEAM_ID)") ;;
        *) die 4 "MacPorts' installer is signed by \"$signer\", not by team $HERMIT_PORT_TEAM_ID." ;;
    esac
    stage "Installing MacPorts."
    # L-408: macOS stops a pkg script after 600 s, and the pkg's postinstall (port selfupdate)
    # can take longer; then installer fails but port is in place, so repair it below instead.
    $sudo installer -pkg "$pkg" -target / >/dev/null 2>&1 || stage "The MacPorts installer reported a failure; checking the install."
    [ -x "$port" ] || die 5 "The MacPorts installer failed."
fi

# Without the ports tree (no PortIndex) port runs but finds no ports (L-408).
index=$root/opt/local/var/macports/sources/rsync.macports.org/macports/release/tarballs/ports/PortIndex
if [ ! -f "$index" ]; then
    stage "Downloading the MacPorts ports tree (port selfupdate)."
    $sudo "$port" -q selfupdate >/dev/null 2>&1
    [ -f "$index" ] || die 5 "MacPorts has no ports tree and \"port selfupdate\" failed; check the network (rsync to rsync.macports.org) and run \"sudo port selfupdate\"."
fi

# Login shells (and hmt's ssh sessions through path_helper) find port without a full path.
paths=$root/etc/paths.d/macports
if [ ! -f "$paths" ]; then
    printf '/opt/local/bin\n/opt/local/sbin\n' | $sudo tee "$paths" >/dev/null || stage "Could not add MacPorts to the PATH."
fi

clt=$(pkgutil --pkg-info com.apple.pkg.CLTools_Executables 2>/dev/null | sed -n 's/^version: //p')
version=$("$port" version 2>/dev/null | sed -n 's/^Version: //p')
printf 'DEVTOOLS clt=%s port=%s\n' "$clt" "$version"
