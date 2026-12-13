#!/bin/sh
# Git credential helper (P4 E3), installed as /usr/local/hermit/bin/git-credential-hermit only while
# [interop] gitCredentials=true in the host's .hermitconfig. git runs it as "<helper> get|store|erase"
# with the request on stdin; it asks hermitd on the host, which asks the host's Git for Windows (and
# so Git Credential Manager). Only https credentials; the host checks the request again.
# The request and the answer pass on stdin, stdout and the HTTP body; the token in a mode-600 header
# file: never a credential in argv or a file. On any error it prints a message and exits 1, and git
# goes on to its next helper or asks. HERMIT_CURL exists for host tests only.
port=@HERMIT_API_PORT@
curl=${HERMIT_CURL:-/usr/bin/curl}
op=${1-}

case $op in
    get|store|erase) ;;
    *) exit 0 ;;   # git's protocol: ignore an operation this helper does not know
esac

token=$(cat "$HOME/.hermit/interop-token" 2>/dev/null)
if [ -z "$token" ]; then
    echo "git-credential-hermit: no interop token in ~/.hermit/interop-token; run Hermit guest setup" >&2
    exit 1
fi

input=$(base64 | tr -d '\n')   # the request, from stdin

header=$( (umask 077; mktemp "${TMPDIR:-/tmp}/hermit-git-credential.XXXXXXXX") ) || exit 1
trap 'rm -f "$header"' EXIT
printf 'Authorization: Bearer %s\n' "$token" > "$header"
# -m 150: the host waits up to 120 s for Git Credential Manager. --noproxy: 10.0.2.2 is never behind
# the session's proxy.
reply=$(printf '{"op":"%s","input":"%s"}' "$op" "$input" | "$curl" -sS -m 150 --noproxy '*' -H "@$header" \
    -H 'Content-Type: application/json' --data-binary @- "http://10.0.2.2:$port/api/interop/git-credential")

case $reply in
    *'"ok":true'*) ;;
    *)
        error=$(printf '%s' "$reply" | sed -n 's/.*"error":"\([^"]*\)".*/\1/p')
        echo "git-credential-hermit: ${error:-no reply from Hermit on the host}" >&2
        exit 1 ;;
esac
printf '%s' "$reply" | sed -n 's/.*"output":"\([A-Za-z0-9+/=]*\)".*/\1/p' | base64 --decode
