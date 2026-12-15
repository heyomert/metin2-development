#!/bin/sh
# Test of the stale pids.json handling (A-58) of deploy/freebsd/rc.d/m2dev and server/stop.py, without the real server.
# In a temporary directory: a fake pids.json whose entries point at (a) a process that runs the expected program (a copy of
# sleep started as ./db), (b) an unrelated live process (sleep, as the boot processes that took the old PIDs after a reboot),
# (c) a PID that no longer exists. The rc script is run with m2dev_dir set to that directory, stop.py is run in it.
#   sh deploy/freebsd/test-m2dev-pids.sh <repo root>    (or pass --installed)
set -eu
[ "$(uname -s)" = FreeBSD ] || { echo "FreeBSD required" >&2; exit 2; }
case ${1:?repo root or --installed} in
    --installed)
        SRC=/usr/local/m2dev-acceptance/server
        RC_SOURCE=/usr/local/etc/rc.d/m2dev ;;
    *)
        SRC=$1/server
        RC_SOURCE=$1/deploy/freebsd/rc.d/m2dev ;;
esac
W=$(mktemp -d "${TMPDIR:-/var/tmp}/m2pids-test.XXXXXX")
RC=$W/m2dev.rc
# Keep the host's rc.conf out of the fixture, even when it overrides m2dev_dir.
export M2DEV_FIXTURE="$W"
sed 's|^load_rc_config .*|m2dev_dir="${M2DEV_FIXTURE:?}"; m2dev_log="$M2DEV_FIXTURE/start.log"; m2dev_enable=YES; m2dev_channels=1|' \
	"$RC_SOURCE" > "$RC"
grep -q '^m2dev_dir=.*M2DEV_FIXTURE' "$RC"
cp "$SRC/stop.py" "$SRC/service_state.py" "$SRC/channels.py" "$W/"
mkdir -p "$W/share/bin"
cp /bin/sleep "$W/share/bin/db"
ln -s "$W/share/bin/db" "$W/db"
fail=0
ok() { echo "PASS $1"; }
no() { echo "FAIL $1"; fail=1; }

# Exercise the FreeBSD lockf/fcntl contract without touching /var/run or MariaDB.
check_start_lock() (
	cd "$W"
	python3 -B - "$1" <<'PY'
import sys
from pathlib import Path
import service_state as service

service.BACKUP_LOCK = Path("backup.lock")
rc = service.run_locked(lambda: 0, starting=True)
sys.exit(0 if rc == int(sys.argv[1]) else 1)
PY
)
exec 4>>"$W/backup.lock"
lockf -t 0 4
check_start_lock 3 4>&- || no "startup bypassed the backup lock"
exec 4>&-
check_start_lock 0 || no "startup lock not released"

sleep 300 & OTHER=$!
sleep 300 & SECOND=$!
sleep 1
DEAD=99999
while kill -0 $DEAD 2>/dev/null; do DEAD=$((DEAD - 1)); done

pidsjson() { # db auth core1
	printf '{\n  "db": {\n    "name": "db",\n    "pid": %s\n  },\n  "auth": {\n    "name": "auth",\n    "pid": %s\n  },\n  "channel": [\n    {\n      "name": "channel1_core1",\n      "pid": %s\n    }\n  ]\n}' "$1" "$2" "$3" > "$W/pids.json"
}

# 1. only foreign and dead PIDs (the A-58 boot case): not running
pidsjson "$OTHER" "$SECOND" "$DEAD"
rc=0
out=$(sh "$RC" status 2>&1) || rc=$?
[ $rc -ne 0 ] && echo "$out" | grep -q "not running" && ok "foreign/dead PIDs are not taken for a running server" || no "foreign/dead PIDs: rc=$rc out=$out"

sh "$RC" stopped || no "foreign/dead PIDs blocked stopped"

# 2. one PID is ours: incomplete, not stopped, and only that PID is listed
(cd "$W" && exec ./db 300) & OURS=$!
sleep 1
[ "$(ps -o args= -p $OURS | awk '{print $1}')" = "./db" ] || no "setup: fake db does not run as ./db"
pidsjson $OURS $OTHER $DEAD
rc=0
out=$(sh "$RC" status 2>&1) || rc=$?
[ $rc -ne 0 ] && echo "$out" | grep -q "^ *$OURS " && ! echo "$out" | grep -q "^ *$OTHER " && ok "partial service, only own PID listed" || no "own PID: rc=$rc out=$out"
if sh "$RC" stopped; then no "partial service accepted as stopped"; else ok "partial service blocks backup"; fi

# A stuck core must block both the db signal and rc's automatic restart.
# Only the test child ignores TERM. It exits naturally after the stop deadline.
cp /bin/sleep "$W/share/bin/game"
ln -s "$W/share/bin/game" "$W/channel1_core1"
(cd "$W" && trap '' TERM && exec ./channel1_core1 40) & CORE=$!
sleep 1
pidsjson "$OURS" "$OTHER" "$CORE"
if sh "$RC" restart > "$W/restart.out" 2>&1; then
    no "restart succeeded despite a stuck core"
fi
grep -q "after 30s" "$W/restart.out" && ok "rc reported stop timeout" || no "missing timeout: $(cat "$W/restart.out")"
[ ! -e "$W/start.log" ] && ok "restart did not run start" || no "start attempted after timeout"
kill -0 "$OURS" && kill -0 "$CORE" && ok "db and slow core still alive" || no "early signal or exit"
wait "$CORE" || no "slow core did not exit naturally"
pidsjson "$OURS" "$OTHER" "$DEAD"

# 3. stop.py signals only the own PID
sh "$RC" stop > "$W/stop.out" 2>&1 || no "rc stop failed"
sleep 1
kill -0 $OTHER 2>/dev/null && ok "stop.py left the foreign process alive" || no "stop.py killed the foreign process $OTHER"
kill -0 $OURS 2>/dev/null && no "stop.py did not stop the own process $OURS" || ok "stop.py stopped the own process"
grep -q "skipping" "$W/stop.out" && ok "stop.py reported the skipped PIDs" || no "stop.py output: $(cat $W/stop.out)"

# 4. after the stop nothing is ours: not running
rc=0
out=$(sh "$RC" status 2>&1) || rc=$?
sh "$RC" stopped || no "cannot confirm stopped"
[ $rc -ne 0 ] && echo "$out" | grep -q "not running" && ok "after the stop: not running" || no "after the stop: rc=$rc out=$out"

# A parse failure is neither positive status nor proof of a full stop.
printf '%s\n' '{"channel":[' > "$W/pids.json"
if sh "$RC" status || sh "$RC" stopped || sh "$RC" restart || [ -e "$W/start.log" ]; then
    no "invalid PID inventory allowed a service operation"
else
    ok "invalid PID inventory blocked status, backup and restart"
fi
kill -0 "$SECOND" && ok "second foreign process untouched" || no "second foreign process lost"
kill "$OTHER" "$SECOND" 2>/dev/null || :
wait 2>/dev/null
echo "work dir (kept): $W"
[ $fail -eq 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $fail
