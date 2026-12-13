#!/bin/bash
# Runs the guest hmtpath tool (with sh) against the vector table shared with hermit_paths_tests.
set -u
tool=$1
vectors=$2
export HERMIT_SHARES=$3   # the share table hmtpath reads (C2 installs /usr/local/hermit/shares)
# L-215: hmtpath checks /Volumes/<name> with readlink. This host has no /Volumes: a readlink stub
# answers like C2's links, except for the names in STUB_REAL_VOLUMES (real macOS volumes).
stubs=$(mktemp -d /tmp/hmtpath-stubs.XXXXXXXX)
trap 'case "$stubs" in /tmp/hmtpath-stubs.*) rm -rf -- "$stubs" ;; esac' EXIT
cat > "$stubs/readlink" <<'EOF2'
#!/bin/sh
case $1 in /Volumes/*) ;; *) exit 1 ;; esac
n=${1#/Volumes/}
case ",${STUB_REAL_VOLUMES-}," in *",$n,"*) exit 1 ;; esac
printf '/Users/wsm/Windows/%s\n' "$n"
EOF2
chmod +x "$stubs/readlink"
export PATH="$stubs:$PATH" STUB_REAL_VOLUMES=
fail=0
count=0
while IFS=$'\t' read -r mode input expected; do
    expected=${expected%$'\r'}
    case $mode in ''|'#'*) continue ;; esac
    count=$((count + 1))
    if got=$(sh "$tool" "-$mode" "$input" 2>/tmp/hmtpath-err.$$); then :; else got='!'
        grep -qF "hmtpath: $input is not shared with macOS; add it in Hermit Settings > Storage > Shared folders" /tmp/hmtpath-err.$$ ||
            { echo "FAIL -$mode [$input]: wrong error text: $(cat /tmp/hmtpath-err.$$)"; fail=1; }
    fi
    [ "$got" = "$expected" ] || { echo "FAIL -$mode [$input] expected [$expected] got [$got]"; fail=1; }
done < "$vectors"
rm -f /tmp/hmtpath-err.$$
# -u is the default; usage errors exit 2.
[ "$(sh "$tool" 'C:\x')" = /Volumes/C/x ] || { echo "FAIL default mode"; fail=1; }
sh "$tool" 2>/dev/null; [ $? -eq 2 ] || { echo "FAIL no argument"; fail=1; }
sh "$tool" -q x 2>/dev/null; [ $? -eq 2 ] || { echo "FAIL bad flag"; fail=1; }
# L-215: a real macOS volume named like a share is not the share. -w refuses it (the share stays
# reachable as ~/Windows/<name>); -u gives the share's folder instead of the clashing /Volumes name.
export STUB_REAL_VOLUMES=E,Hermit-share
out=$(sh "$tool" -w /Volumes/E/x 2>&1); rc=$?
[ $rc -eq 1 ] || { echo "FAIL clash -w: exit $rc [$out]"; fail=1; }
case $out in *"/Volumes/E is a macOS volume, not the Hermit share; use ~/Windows/E"*) ;; *) echo "FAIL clash -w message [$out]"; fail=1 ;; esac
[ "$(sh "$tool" -w '~/Windows/E/x')" = 'E:\x' ] || { echo "FAIL clash ~/Windows"; fail=1; }
[ "$(sh "$tool" -u 'E:\x')" = /Users/wsm/Windows/E/x ] || { echo "FAIL clash -u: [$(sh "$tool" -u 'E:\x')]"; fail=1; }
[ "$(sh "$tool" -u 'H:\Hermit-share\inner\y')" = /Volumes/inner/y ] || { echo "FAIL clash -u other share"; fail=1; }
[ "$(sh "$tool" -w /Volumes/D/z)" = 'D:\z' ] || { echo "FAIL clash -w other share"; fail=1; }
export STUB_REAL_VOLUMES=
# Installed as hmtpath (no .sh), it names itself hmtpath.
hdir=$(mktemp -d /tmp/hmtpath-test.XXXXXXXX)
cp "$tool" "$hdir/hmtpath"
case $(sh "$hdir/hmtpath" 'Q:\nowhere' 2>&1) in "hmtpath: Q:\nowhere is not shared with macOS"*) ;; *) echo "FAIL hmtpath name"; fail=1 ;; esac
case $(sh "$hdir/hmtpath" 2>&1) in "usage: hmtpath "*) ;; *) echo "FAIL hmtpath usage"; fail=1 ;; esac
rm -rf -- "$hdir"
[ "$count" -ge 30 ] || { echo "only $count vectors read"; fail=1; }
[ $fail -eq 0 ] && echo "hmtpath-tests: $count vectors ok"
exit $fail
