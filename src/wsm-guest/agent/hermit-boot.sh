#!/bin/sh
# Run once per boot as root by the com.hermit.boot LaunchDaemon (RunAtLoad). Runs boot.command
# from /etc/hermit.conf through /bin/sh -c; output goes to /var/log/hermit-boot.log. Hermit never
# creates the conf file. It is root-owned in /etc, and only an administrator (sudo with the
# account password, or passwordless sudo when [user] passwordlessSudo is on) can write it, so
# running it as root grants nothing new. HERMIT_TEST_ROOT prefixes both paths for host tests.
root=${HERMIT_TEST_ROOT-}
conf=$root/etc/hermit.conf
log=$root/var/log/hermit-boot.log
[ -r "$conf" ] || exit 0

# Root runs this command: the conf must belong to root and be writable by no one else (L8).
# Under HERMIT_TEST_ROOT the fixture belongs to the test user.
want_uid=0
[ -n "$root" ] && want_uid=$(id -u)
set -- $(ls -ldn "$conf")
case "${1-}" in
    ?????w*|????????w*) owner_ok=false ;;
    *) owner_ok=true ;;
esac
if [ "$owner_ok" != true ] || [ "${3-}" != "$want_uid" ]; then
    echo "hermit-boot: $(date): $conf must be owned by root and not group or other writable; boot.command skipped" >> "$log" 2>&1
    exit 1
fi

cr=$(printf '\r')
section=
cmd=
while IFS= read -r line || [ -n "$line" ]; do
    line=$(printf '%s' "${line%"$cr"}" | sed 's/^[[:space:]]*//; s/[[:space:]]*$//')
    case $line in
        ''|'#'*|';'*) continue ;;
        '['*']') section=$(printf '%s' "${line#?}" | sed 's/\]$//; s/^[[:space:]]*//; s/[[:space:]]*$//'); continue ;;
        *=*) ;;
        *) continue ;;
    esac
    key=$(printf '%s' "${line%%=*}" | sed 's/[[:space:]]*$//')
    [ "$section.$key" = boot.command ] || continue
    cmd=$(printf '%s' "${line#*=}" | sed 's/^[[:space:]]*//')
done < "$conf"
[ -n "$cmd" ] || exit 0

{
    echo "hermit-boot: $(date): running boot.command"
    /bin/sh -c "$cmd"
    rc=$?
    echo "hermit-boot: exit $rc"
    exit $rc
} >> "$log" 2>&1
