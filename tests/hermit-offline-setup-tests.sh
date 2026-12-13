#!/bin/bash
# wsm-offline-setup.sh (Recovery) against a fake diskutil, dscl, defaults and chown, on a fake
# Data volume. L-320: an imported instance already has the wsm account, with its source's
# password, and --repair makes a new password (payload "password-new"). dscl in Recovery cannot
# change an existing password without the old one (it asks on the terminal and setup hangs), so
# the account keeps its password and the disk keeps its kcpassword (Hermit reads it back after
# sign-in). A repair with Hermit's stored password writes kcpassword as before.
set -uo pipefail
export PATH="/usr/bin:$PATH"
script=$(realpath "$1")
base=$(mktemp -d /tmp/hermit-offline-setup-tests.XXXXXXXX)
cleanup() {
    case "$base" in /tmp/hermit-offline-setup-tests.*) rm -rf -- "$base";; *) exit 1;; esac
}
trap cleanup EXIT
mkdir -p "$base/mock"
export PATH="$base/mock:$PATH"
export LOG="$base/calls.log" DATA="$base/data"
cat > "$base/mock/diskutil" <<'MOCK'
#!/bin/sh
case "$*" in
    "apfs list") echo "    |   APFS Volume Disk (Role):   disk3s5 (Data)" ;;
    "mount disk3s5") ;;
    "info disk3s5") echo "   Mount Point:               $DATA" ;;
    *) exit 0 ;;   # "info /Volumes/*": no volume there
esac
MOCK
cat > "$base/mock/dscl" <<'MOCK'
#!/bin/sh
echo "dscl $*" >> "$LOG"
case "$*" in *" -read "*) [ -n "${ACCOUNT_EXISTS:-}" ] ;; esac
MOCK
cat > "$base/mock/defaults" <<'MOCK'
#!/bin/sh
[ "$1" = write ] && mkdir -p "$(dirname "$2")" && touch "$2"
exit 0
MOCK
printf '#!/bin/sh\nexit 0\n' > "$base/mock/chown"
chmod +x "$base/mock/"*

fail=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }
# run <account exists: 1 or ""> <new password: 1 or "">
run() {
    rm -rf "$DATA" "$base/payload"; : > "$LOG"
    mkdir -p "$DATA/private/var/db/dslocal/nodes/Default" "$DATA/private/etc" "$base/payload"
    printf 'pw-new' > "$base/payload/password"
    printf 'kc-new' > "$base/payload/kcpassword"
    echo "ssh-ed25519 AAAA wsm-runtime" > "$base/payload/authorized_keys"
    [ -n "$2" ] && : > "$base/payload/password-new"
    [ -n "$1" ] && printf 'kc-source' > "$DATA/private/etc/kcpassword"
    ACCOUNT_EXISTS=$1 sh "$script" "$base/payload" > "$base/out.log" 2>&1 < /dev/null
}
kc() { cat "$DATA/private/etc/kcpassword"; }

run 1 1
check "import repair: runs to the end" 'grep -q "wsm-setup: done" "$base/out.log"'
check "import repair: no dscl password change (it would ask for the old one)" '! grep -q -- "-passwd" "$LOG"'
check "import repair: account not created again" '! grep -- "-create" "$LOG" | grep -vq "_hermit Password \*\$"'
check "import repair: _hermit has no usable password again" 'grep -q -- "-create /Local/Target/Users/_hermit Password \*" "$LOG"'
check "import repair: _hermit key and rule refreshed" '[ -s "$DATA/private/var/hermit/.ssh/authorized_keys" ] && [ -s "$DATA/private/etc/sudoers.d/hermit" ]'
check "import repair: the disk keeps its kcpassword" '[ "$(kc)" = kc-source ]'

run 1 ""
check "repair with the stored password: runs to the end" 'grep -q "wsm-setup: done" "$base/out.log"'
check "repair with the stored password: no dscl password change" '! grep -q -- "-passwd" "$LOG"'
check "repair with the stored password: kcpassword written" '[ "$(kc)" = kc-new ]'

run "" 1
check "new install: account created with the password" 'grep -q -- "-create /Local/Target/Users/wsm\$" "$LOG" && grep -q -- "-passwd /Local/Target/Users/wsm pw-new" "$LOG"'
check "new install: kcpassword written" '[ "$(kc)" = kc-new ]'
# 0.3.2: Hermit's privileged login, hidden, key only (with no forwarding), passwordless sudo for it alone.
check "new install: _hermit created hidden" 'grep -q -- "-create /Local/Target/Users/_hermit IsHidden 1" "$LOG" && grep -q -- "-create /Local/Target/Users/_hermit UniqueID 450" "$LOG"'
check "new install: _hermit has no usable password (M-27.2)" 'grep -q -- "-create /Local/Target/Users/_hermit Password \*" "$LOG" && ! grep -q -- "-passwd /Local/Target/Users/_hermit" "$LOG"'
check "new install: _hermit key only" '[ "$(cat "$DATA/private/var/hermit/.ssh/authorized_keys")" = "restrict,pty ssh-ed25519 AAAA wsm-runtime" ]'
check "new install: _hermit sudo rule" '[ "$(cat "$DATA/private/etc/sudoers.d/hermit")" = "_hermit ALL=(ALL) NOPASSWD: ALL" ]'
check "new install: wsm keeps its rule" '[ "$(cat "$DATA/private/etc/sudoers.d/wsm")" = "wsm ALL=(ALL) NOPASSWD: ALL" ]'

[ "$fail" -eq 0 ] || { echo "--- last setup output"; cat "$base/out.log"; }
exit "$fail"
