#!/bin/sh
# Hermit's privileged login and the macOS user's passwordless sudo (0.3.2, security review
# L-4.1/L-9.1; guest_privileged.hpp). hermitd runs this as root with "sh -s" and sends these
# variables first. Idempotent.
#
#   HERMIT_PRIV_KEY   the host's public key ("ssh-ed25519 ..."): makes the hidden account _hermit
#                     if it is missing, and sets its key (SSH login with this key only) and its
#                     passwordless sudo (/etc/sudoers.d/hermit). Empty: this step is skipped.
#   HERMIT_WSM_SUDO   "on" writes /etc/sudoers.d/wsm (the macOS user's passwordless sudo, as the
#                     first-boot setup does), "off" removes it, empty leaves it as it is. "off"
#                     runs only over _hermit's own login (SUDO_USER=_hermit), so Hermit never
#                     takes away its only way in.
# Every sudoers file is checked with visudo before one rename puts it in place. Each run also keeps
# sshd's "Match User _hermit" block (key only), checked with sshd -t (review M-27.2).
# Host tests only: HERMIT_TEST_ROOT prefixes every absolute path; HERMIT_DSCL, HERMIT_VISUDO and
# HERMIT_SSHD replace dscl, visudo and sshd.
set -u
root=${HERMIT_TEST_ROOT-}
dscl=${HERMIT_DSCL-/usr/bin/dscl}
visudo=${HERMIT_VISUDO-/usr/sbin/visudo}
sshd=${HERMIT_SSHD-/usr/sbin/sshd}
priv=_hermit
home=/private/var/hermit
user=wsm
sudoers=$root/etc/sudoers.d

# put_sudoers <file> <line>: a dot name first (sudo skips files with a dot), root-owned, mode
# 440, checked by visudo, then renamed over the old file.
put_sudoers() {
    new=$sudoers/.$1.hermit-new
    printf '%s\n' "$2" > "$new" && chmod 440 "$new" || { rm -f "$new"; return 1; }
    if [ -z "$root" ]; then chown root:wheel "$new" || { rm -f "$new"; return 1; }; fi
    "$visudo" -cqf "$new" >/dev/null 2>&1 || { echo "hermit-privileged: visudo refused the $1 rule" >&2; rm -f "$new"; return 1; }
    mv -f "$new" "$sudoers/$1"
}

mkdir -p "$sudoers" || exit 1

if [ -n "${HERMIT_PRIV_KEY-}" ]; then
    case $HERMIT_PRIV_KEY in "ssh-ed25519 "*) ;; *) echo "hermit-privileged: bad key" >&2; exit 2 ;; esac
    [ "$(printf '%s' "$HERMIT_PRIV_KEY" | wc -l)" -eq 0 ] || { echo "hermit-privileged: bad key" >&2; exit 2; }
    if ! "$dscl" . -read "/Users/$priv" UniqueID >/dev/null 2>&1; then
        # Hidden (below 500 and IsHidden): never on the login window or in Users & Groups.
        uid=
        n=450
        while [ "$n" -le 499 ]; do
            if [ -z "$("$dscl" . -search /Users UniqueID "$n" 2>/dev/null)" ]; then uid=$n; break; fi
            n=$((n + 1))
        done
        [ -n "$uid" ] || { echo "hermit-privileged: no free user ID from 450 to 499" >&2; exit 3; }
        "$dscl" . -create "/Users/$priv" || exit 3
        "$dscl" . -create "/Users/$priv" UserShell /bin/zsh || exit 3
        "$dscl" . -create "/Users/$priv" RealName "Hermit" || exit 3
        "$dscl" . -create "/Users/$priv" UniqueID "$uid" || exit 3
        "$dscl" . -create "/Users/$priv" PrimaryGroupID 20 || exit 3
        "$dscl" . -create "/Users/$priv" NFSHomeDirectory "$home" || exit 3
        "$dscl" . -create "/Users/$priv" IsHidden 1 || exit 3
        echo "hermit-privileged: made $priv ($uid)"
    fi
    # No usable password (review M-27.2), set on every run: nothing to see in an argv, nothing
    # for su or sshd to take. Only the key logs in.
    "$dscl" . -create "/Users/$priv" Password '*' || exit 3
    # Remote Login limited to a group (as the first-boot setup does for wsm): _hermit joins it.
    if "$dscl" . -read /Groups/com.apple.access_ssh >/dev/null 2>&1 &&
       ! "$dscl" . -read /Groups/com.apple.access_ssh GroupMembership 2>/dev/null | grep -qw -- "$priv"; then
        "$dscl" . -append /Groups/com.apple.access_ssh GroupMembership "$priv" || exit 3
    fi
    mkdir -p "$root$home/.ssh" && chmod 755 "$root$home" && chmod 700 "$root$home/.ssh" || exit 3
    keys=$root$home/.ssh/authorized_keys
    # restrict: no forwarding, no ~/.ssh/rc, nothing a later OpenSSH adds; pty again for hmt -u root.
    printf 'restrict,pty %s\n' "$HERMIT_PRIV_KEY" > "$keys.hermit-new" &&
        chmod 600 "$keys.hermit-new" && mv -f "$keys.hermit-new" "$keys" || exit 3
    # sshd wants the account to own its home and keys.
    if [ -z "$root" ]; then chown -R "$priv:staff" "$home" || exit 3; fi
    put_sudoers hermit "$priv ALL=(ALL) NOPASSWD: ALL" || exit 4
fi

# sshd: _hermit logs in with its key only, also if it ever gets a password (review M-27.2). Only
# where sshd_config includes sshd_config.d; kept only if sshd -t accepts the whole set. A failure
# here only warns: without a password the key is the only way in anyway.
sshd_conf=$root/etc/ssh/sshd_config.d/100-hermit.conf
if grep -q '^Include /etc/ssh/sshd_config.d/\*' "$root/etc/ssh/sshd_config" 2>/dev/null; then
    printf 'Match User %s\n\tPasswordAuthentication no\n\tKbdInteractiveAuthentication no\n\tAuthenticationMethods publickey\nMatch all\n' "$priv" > "$sshd_conf.hermit-new" &&
        chmod 644 "$sshd_conf.hermit-new" && mv -f "$sshd_conf.hermit-new" "$sshd_conf"
    if ! "$sshd" -t >/dev/null 2>&1; then
        rm -f "$sshd_conf" "$sshd_conf.hermit-new"
        echo "hermit-privileged: warning: sshd refused the key-only block for $priv; left out" >&2
    fi
else
    echo "hermit-privileged: warning: sshd_config has no Include of sshd_config.d; key-only block for $priv not set" >&2
fi

case ${HERMIT_WSM_SUDO-} in
    on) put_sudoers "$user" "$user ALL=(ALL) NOPASSWD: ALL" || exit 5 ;;
    off)
        if [ "${SUDO_USER-}" != "$priv" ]; then
            echo "hermit-privileged: the passwordless sudo of $user stays: this did not run over $priv's login" >&2
            exit 6
        fi
        rm -f "$sudoers/$user" || exit 5 ;;
    '') ;;
    *) echo "hermit-privileged: HERMIT_WSM_SUDO must be on, off or empty" >&2; exit 2 ;;
esac

"$visudo" -cq >/dev/null 2>&1 || { echo "hermit-privileged: visudo -c reports a problem in the sudoers files" >&2; exit 7; }
echo "hermit-privileged: done"
