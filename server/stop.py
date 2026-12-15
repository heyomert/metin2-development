import os
import signal
import subprocess
import sys
import time

sys.dont_write_bytecode = True
import service_state as service


def remaining(entries, allowed, deadline, signalled):
    while True:
        try:
            live, extra = service.inventory(entries)
            break
        except service.MissingExecutablePath as exc:
            # FreeBSD can drop the executable path before ps loses the exiting
            # process. Recheck the whole inventory before authorizing any signal.
            if not exc.pids <= signalled:
                raise
            budget = deadline - time.monotonic()
            if budget <= 0:
                raise RuntimeError(f"stop timed out after 30s: {exc}") from exc
            time.sleep(min(0.2, budget))
    if extra or not live.keys() <= allowed:
        raise RuntimeError(f"unexpected processes during stop: {extra or live}")
    if live and time.monotonic() >= deadline:
        raise RuntimeError(f"processes still running after 30s: {live}")
    return live


def stop_pid(pid, name, entries, allowed, deadline, signalled):
    if remaining(entries, allowed, deadline, signalled).get(name) != pid:
        print(f"> PID {pid} ({name}) gone or reused, skipping.")
        return
    try:
        os.kill(pid, signal.SIGTERM)
        signalled.add(pid)
    except ProcessLookupError:
        print(f"> PID {pid} ({name}) already exited.")


def stop():
    entries = service.read_pids()
    if os.name == "nt":
        if not entries:
            return 1
        for name, pid in sorted(entries.items(), key=lambda pair: (pair[0] == "db", pair[0] == "auth")):
            image = os.path.basename(service.executable(name)) + ".exe"
            subprocess.run(["taskkill", "/F", "/PID", str(pid), "/FI", f"IMAGENAME eq {image}"],
                           check=True)
        return 0

    live, extra = service.inventory(entries)
    if extra:
        raise RuntimeError(f"untracked processes {extra}, refusing to signal")
    if not live:
        print("m2dev is not running.")
        return 1
    for name in entries.keys() - live.keys():
        print(f"> PID {entries[name]} ({name}) gone or reused, skipping.")

    allowed = set(live)
    deadline = time.monotonic() + 30
    # Never stop db while a game process might still be flushing its state.
    for group in (entries.keys() - {"auth", "db"}, {"auth"}, {"db"}):
        signalled = set()
        for name in sorted(group & live.keys()):
            print(f"> Stopping {name} (PID {live[name]})...")
            stop_pid(live[name], name, entries, allowed, deadline, signalled)
        while True:
            live = remaining(entries, allowed, deadline, signalled)
            if not (group & live.keys()):
                allowed = set(live)
                break
            time.sleep(0.2)
    if live:
        raise RuntimeError(f"processes still running: {live}")
    print("m2dev stopped.")
    return 0


if __name__ == "__main__":
    sys.exit(service.run_locked(stop))
