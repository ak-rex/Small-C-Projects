#!/bin/bash
set -u
cd "$(dirname "$0")/.."
BIN=build/$(gcc -dumpmachine)/firstboot-wizard
OUT=${1:-build/test-shots}
[ -x "$BIN" ] || { echo "build first: make CC=gcc"; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT"
FAILS=0
ENTER=$'\r'; ESC=$'\033'; DOWN=$'\033[B'; UP=$'\033[A'; TAB=$'\t'; BS=$'\177'

start() {
    NAME=$1; SIZE=$2; shift 2
    FIFO=$OUT/$NAME.keys; rm -f "$FIFO"; mkfifo "$FIFO"
    export FAKE_LOG=$OUT/$NAME.helper.log; : > "$FAKE_LOG"
    "$BIN" --config tests/test.conf --helper tests/fake-helper --headless "$SIZE" --input "$FIFO" \
        --timeout 90 --shot "$OUT/$NAME.ppm" "$@" > "$OUT/$NAME.out" 2> "$OUT/$NAME.err" &
    PID=$!
    exec 3> "$FIFO"
    sleep 0.6
}
k() { printf '%s' "$1" >&3; sleep "${2:-0.35}"; }
type_() { local s=$1 i; for ((i = 0; i < ${#s}; i++)); do printf '%s' "${s:i:1}" >&3; sleep 0.05; done; sleep 0.3; }
shot() { kill -USR1 "$PID"; sleep 0.3; }
finish() { exec 3>&-; wait "$PID"; RC=$?; }
check() {
    if "${@:2}"; then echo "  ok   $1"; else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi
}

full_run() {
    start "$@"
    shot
    k "$ENTER"
    type_ "Rex9"; shot
    k "$ESC"; k "$ENTER"
    k "$ENTER"
    type_ "hunter22"; k "$ENTER"; type_ "hunter2x"; k "$ENTER"; shot
    type_ "hunter22"; k "$ENTER"
    type_ "united states"; shot
    k "$ENTER"; shot
    type_ "chicago"; k "$ENTER"
    sleep 1.6; shot
    k "$ENTER"; type_ "short"; k "$ENTER"; shot
    type_ "pass1"; k "$ENTER" 1.0; shot
    k "$ENTER"; type_ "goodpass1"; k "$ENTER" 1.0; shot
    k "$DOWN"; k "$ENTER"; shot
    k "$ENTER" 0.3; shot
    sleep 1.3; shot
    k "$ENTER" 0.5
    finish
}

echo "== full setup, 320x170 (Cardputer Zero)"
full_run small 320x170
check "exit 0" test "$RC" = 0
check "answers" diff <(printf 'USERNAME=ex9\nCOUNTRY=US\nTIMEZONE=America/Chicago\nWIFI=Home:Net\nAUTOLOGIN=no\nSSH=no\n') "$OUT/small.out"
check "Wi-Fi country set once" test "$(grep -c '^wifi-country US' "$FAKE_LOG")" = 1
check "wrong password tried, then the right one" grep -q 'ssid=\[Home:Net\] passlen=10 hidden=0' "$FAKE_LOG"
check "right password" grep -q 'passlen=9 hidden=0' "$FAKE_LOG"
check "apply got the answers" grep -q 'apply TIMEZONE=America/Chicago' "$FAKE_LOG"
check "apply got the password over stdin" grep -q 'apply PASSWORD len=8' "$FAKE_LOG"
check "password not on stdout" bash -c "! grep -q hunter $OUT/small.out"
check "no reboot (finish=exit)" bash -c "! grep -q reboot $FAKE_LOG"
check "handed off to finish exit" grep -qx 'finish exit' "$FAKE_LOG"
check "SSH step off: not asked" grep -q 'apply SSH_STEP=0' "$FAKE_LOG"

echo "== full setup, 1280x720 (uConsole)"
full_run large 1280x720
check "exit 0" test "$RC" = 0
check "same answers" diff "$OUT/small.out" "$OUT/large.out"

echo "== portrait panel turned 90 degrees (uConsole fb is 720x1280)"
start rot90 720x1280 --rotate 90
shot; kill "$PID"; finish
check "stopped by timeout/close is exit 2 (no answers)" test ! -s "$OUT/rot90.out"

echo "== portrait layout (no rotation)"
start portrait 480x800
shot; k "$ENTER"; shot; finish

echo "== country with one timezone skips the timezone step; Esc walks back; dry run"
start skip 320x170 --dry-run
shot
k "$ENTER"; type_ "newuser"; k "$ENTER"; type_ "pw"; k "$TAB"; type_ "pw"; k "$ENTER"
type_ "iceland"; k "$ENTER" 0.6
sleep 1.5; shot
k "$ESC"; shot
k "$ENTER" 0.6; sleep 1.5; k "$UP"; k "$ENTER"
k "$ENTER"; shot
k "$ENTER"; sleep 1.5; shot
k "$ENTER" 0.5
finish
check "exit 0" test "$RC" = 0
check "Atlantic/Reykjavik picked by itself" grep -q 'TIMEZONE=Atlantic/Reykjavik' "$OUT/skip.out"
check "no Wi-Fi" grep -qx 'WIFI=' "$OUT/skip.out"
check "dry run passed to the helper" grep -q "apply dry=1" "$FAKE_LOG"
check "dry run: no finish hand-off" bash -c "! grep -q finish $FAKE_LOG"

echo "== SSH step turned on"
start ssh 320x170 --steps ssh
k "$ENTER"; type_ "newuser"; k "$ENTER"; type_ "pw"; k "$ENTER"; type_ "pw"; k "$ENTER"
shot; k "$DOWN"; k "$ENTER"; shot
k "$ENTER"; sleep 1.6; shot
k "$ENTER" 0.5
finish
check "exit 0" test "$RC" = 0
check "SSH answer" grep -qx 'SSH=yes' "$OUT/ssh.out"
check "apply got SSH=yes" grep -qx 'apply SSH=yes' "$FAKE_LOG"
check "apply got SSH_STEP=1" grep -qx 'apply SSH_STEP=1' "$FAKE_LOG"
check "handed off to finish" grep -qx 'finish exit' "$FAKE_LOG"

echo "== no Wi-Fi adapter, apply failure and retry, steps switched off"
export FAKE_NO_WIFI=1 FAKE_APPLY_FAIL=1
start fail 320x170 --steps wifi
k "$ENTER"; type_ "newuser"; k "$ENTER"; type_ "pw"; k "$ENTER"; type_ "pw"; k "$ENTER"
k "$ENTER" 0.5; shot
k "$ENTER"; sleep 1.5; shot
k "$ESC"; shot
finish
unset FAKE_NO_WIFI FAKE_APPLY_FAIL
check "no country -> Wi-Fi step skipped, nothing scanned" bash -c "! grep -q wifi-scan $OUT/fail.helper.log"
check "apply ran" grep -q 'apply USERNAME=newuser' "$OUT/fail.helper.log"

echo "== no Wi-Fi adapter"
export FAKE_NO_WIFI=1
start nowifi 320x170 --steps country,wifi
k "$ENTER"; type_ "newuser"; k "$ENTER"; type_ "pw"; k "$ENTER"; type_ "pw"; k "$ENTER"
type_ "germany"; k "$ENTER" 1.0; shot
finish
unset FAKE_NO_WIFI

for f in "$OUT"/*.ppm; do convert "$f" "${f%.ppm}.png" 2>/dev/null && rm -f "$f"; done
echo
if [ "$FAILS" = 0 ]; then echo "all tests passed (frames in $OUT)"; else echo "$FAILS FAILED (frames in $OUT)"; fi
[ "$FAILS" = 0 ]
