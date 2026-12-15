import os
import subprocess
import sys
import time

sys.dont_write_bytecode = True
import service_state as service


def start_process(name, directory):
    program = service.executable(name)
    cwd = service.ROOT / "channels" / directory
    if os.name == "nt":
        program = str(cwd / (program + ".exe"))
    # Detach from the boot console so its SIGHUP cannot stop the game.
    return subprocess.Popen([program], cwd=cwd, start_new_session=os.name != "nt",
                            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)


def start(count):
    expected = service.programs(count)
    if os.name != "nt":
        live, extra = service.inventory(service.read_pids())
        if live or extra:
            print("m2dev: processes still running, refusing a second start.", file=sys.stderr)
            return 1
    children = {}
    # Check write access before launching. Keep partial starts stoppable.
    service.publish({})
    for name, directory in expected.items():
        print(f"> Starting {name}...", flush=True)
        try:
            proc = start_process(name, directory)
        except OSError as err:
            print(f"> Failed to start {name}: {err}", file=sys.stderr)
            return 1
        children[name] = proc
        try:
            service.publish({n: p.pid for n, p in children.items()})
        except OSError:
            # Only the new child is absent from the last atomic PID record.
            # The launcher still owns it. Never abandon it for a PID-based retry.
            print(f"> PID write failed for {name} ({proc.pid}), stopping child.", file=sys.stderr)
            proc.terminate()
            proc.wait(timeout=30)
            raise
        time.sleep(1)
        for child_name, child in children.items():
            code = child.poll()
            if code is not None:
                print(f"> {child_name} exited during startup ({code}).", file=sys.stderr)
                return 1
    if os.name != "nt" and service.status(count) != 0:
        return 1
    print("> The server is running!")
    return 0


if __name__ == "__main__":
    arg = sys.argv[1] if len(sys.argv) > 1 else input("How many channels to start? ")
    sys.exit(service.run_locked(lambda: start(int(arg)), starting=True))
