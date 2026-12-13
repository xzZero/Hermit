#!/bin/bash
# 0.3.2 (security review L-4.1/L-9.1): hermit-privileged.sh under HERMIT_TEST_ROOT with a fake
# dscl (a directory of "user attr value" lines) and a fake visudo. Checks: the hidden _hermit
# account is made once with its key and sudo rule; the macOS user's rule is written on "on" and
# removed on "off" only over _hermit's login; a rule visudo refuses never replaces the old one.
set -uo pipefail
export PATH="/usr/bin:$PATH"
script=$(realpath "$1")
base=$(mktemp -d /tmp/hermit-privileged-tests.XXXXXXXX)
cleanup() {
    case "$base" in /tmp/hermit-privileged-tests.*) rm -rf -- "$base";; *) exit 1;; esac
}
trap cleanup EXIT
mkdir -p "$base/mock" "$base/root/etc/sudoers.d"
export HERMIT_TEST_ROOT="$base/root" HERMIT_DSCL="$base/mock/dscl" HERMIT_VISUDO="$base/mock/visudo" HERMIT_SSHD="$base/mock/sshd"
mkdir -p "$base/root/etc/ssh/sshd_config.d"
printf 'Include /etc/ssh/sshd_config.d/*\nUsePAM yes\n' > "$base/root/etc/ssh/sshd_config"
export DS="$base/ds" LOG="$base/calls.log"
: > "$DS"
# dscl . -read|-search|-create|-append|-passwd, on "record attr value" lines in $DS.
cat > "$base/mock/dscl" <<'MOCK'
#!/bin/sh
echo "dscl $*" >> "$LOG"
[ "$1" = . ] || exit 90
case $2 in
    -read) grep -q "^$3 ${4:-}" "$DS" || exit 56; grep "^$3 ${4:-}" "$DS" | cut -d' ' -f2- ;;
    -search) grep " $4 $5\$" "$DS" | cut -d' ' -f1 ;;
    -create) [ $# -ge 5 ] && echo "$3 $4 $5" >> "$DS" || echo "$3 " >> "$DS" ;;
    -append) echo "$3 $4 $5" >> "$DS" ;;
    -passwd) [ ${#4} -eq 40 ] && echo "$3 password set" >> "$DS" ;;
    *) exit 91 ;;
esac
MOCK
# visudo -cqf <file> refuses a file holding REFUSE; visudo -cq (all files) fails with VISUDO_ALL_FAIL.
cat > "$base/mock/visudo" <<'MOCK'
#!/bin/sh
echo "visudo $*" >> "$LOG"
if [ "$1" = -cqf ]; then ! grep -q REFUSE "$2"; else [ -z "${VISUDO_ALL_FAIL:-}" ]; fi
MOCK
# sshd -t fails with SSHD_FAIL.
cat > "$base/mock/sshd" <<'MOCK'
#!/bin/sh
echo "sshd $*" >> "$LOG"
[ "$1" = -t ] && [ -z "${SSHD_FAIL:-}" ]
MOCK
chmod +x "$base/mock/"*
key='ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIFakeKeyForTests wsm-runtime'
sd="$base/root/etc/sudoers.d"
fail=0
run() {   # name expected_rc key wsm_sudo [sudo_user]
    : > "$LOG"
    HERMIT_PRIV_KEY=$3 HERMIT_WSM_SUDO=$4 SUDO_USER=${5:-} sh "$script" > "$base/out" 2>&1; rc=$?
    [ "$rc" = "$2" ] || { echo "FAIL $1: rc=$rc (want $2)"; cat "$base/out"; fail=1; }
}
check() { "$@" || { echo "FAIL: $*"; fail=1; }; }

# Fresh guest: the account, its key and its rule; the user's rule stays as it was (absent).
echo "/Users/root UniqueID 0" >> "$DS"
echo "/Users/x UniqueID 450" >> "$DS"   # 450 taken: 451 is used
echo "/Groups/com.apple.access_ssh GroupMembership wsm" >> "$DS"
run makes_account 0 "$key" ""
check grep -qx "/Users/_hermit UniqueID 451" "$DS"
check grep -qx "/Users/_hermit IsHidden 1" "$DS"
check grep -qx "/Users/_hermit NFSHomeDirectory /private/var/hermit" "$DS"
# Review M-27.2: no usable password (none in any argv), key only.
check grep -qx "/Users/_hermit Password \*" "$DS"
grep -q -- "-passwd" "$LOG" && { echo "FAIL a password was set through argv"; fail=1; }
check grep -qx "/Groups/com.apple.access_ssh GroupMembership _hermit" "$DS"
check test "$(cat "$base/root/private/var/hermit/.ssh/authorized_keys")" = "restrict,pty $key"
conf="$base/root/etc/ssh/sshd_config.d/100-hermit.conf"
check test "$(cat "$conf")" = "$(printf 'Match User _hermit\n\tPasswordAuthentication no\n\tKbdInteractiveAuthentication no\n\tAuthenticationMethods publickey\nMatch all')"
check grep -qx "sshd -t" "$LOG"
check test "$(cat "$sd/hermit")" = "_hermit ALL=(ALL) NOPASSWD: ALL"
check test ! -e "$sd/wsm"
check grep -q "visudo -cqf $sd/.hermit.hermit-new" "$LOG"
check grep -qx "visudo -cq" "$LOG"
ls -A "$sd" | grep -q hermit-new && { echo "FAIL a .hermit-new file was left"; fail=1; }

# Again: nothing is made twice; the key is refreshed.
run idempotent 0 "${key}2" ""
check test "$(grep -c '^/Users/_hermit UniqueID' "$DS")" = 1
check test "$(grep -c 'GroupMembership _hermit' "$DS")" = 1
grep "dscl . -create" "$LOG" | grep -vq " Password \*$" && { echo "FAIL idempotent: created again"; fail=1; }
# Review round 15: no usable password on every run, not only at creation.
check grep -qx "dscl . -create /Users/_hermit Password \*" "$LOG"
check grep -q "FakeKeyForTests wsm-runtime2\$" "$base/root/private/var/hermit/.ssh/authorized_keys"

# A key that is not one ssh-ed25519 line: nothing changes.
run rejects_rsa 2 "ssh-rsa AAAA x" ""
run rejects_two_lines 2 "$key
ssh-ed25519 AAAA other" ""
check grep -q "FakeKeyForTests wsm-runtime2\$" "$base/root/private/var/hermit/.ssh/authorized_keys"

# The user's passwordless sudo: on writes it, off over another login keeps it, off over _hermit removes it.
run sudo_on 0 "" on
check test "$(cat "$sd/wsm")" = "wsm ALL=(ALL) NOPASSWD: ALL"
grep -q "dscl" "$LOG" && { echo "FAIL sudo_on: the account step ran without a key"; fail=1; }
run sudo_off_wrong_login 6 "" off wsm
check test -e "$sd/wsm"
run sudo_off 0 "" off _hermit
check test ! -e "$sd/wsm"
check test -e "$sd/hermit"
run sudo_off_again 0 "" off _hermit
run bad_mode 2 "" maybe

# A rule visudo refuses never replaces the file in place.
echo "keep me" > "$sd/wsm"
sed 's/NOPASSWD: ALL"/NOPASSWD: ALL REFUSE"/' "$script" > "$base/refusing.sh"
: > "$LOG"
HERMIT_PRIV_KEY= HERMIT_WSM_SUDO=on sh "$base/refusing.sh" > "$base/out" 2>&1; rc=$?
check test "$rc" = 5
check test "$(cat "$sd/wsm")" = "keep me"
ls -A "$sd" | grep -q hermit-new && { echo "FAIL refused rule left a .hermit-new file"; fail=1; }

# sshd refuses the block: it goes again, with a warning; the rest still works.
SSHD_FAIL=1 run sshd_refused 0 "" ""
check test ! -e "$conf"
check grep -q "warning: sshd" "$base/out"
run sshd_back 0 "" ""
check test -e "$conf"
# No Include of sshd_config.d in sshd_config: nothing written there.
rm -f "$conf"; printf 'UsePAM yes\n' > "$base/root/etc/ssh/sshd_config"
run sshd_no_include 0 "" ""
check test ! -e "$conf"
check grep -q "warning: sshd" "$base/out"

# A broken sudoers set is reported.
VISUDO_ALL_FAIL=1 run whole_check_fails 7 "" ""

[ "$fail" = 0 ] && echo "hermit-privileged tests passed"
exit "$fail"
