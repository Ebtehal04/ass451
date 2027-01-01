"""Repeat the specified N/B cases on Linux and save the terminal readings."""
import argparse
import csv
import errno
import hashlib
import json
import os
import platform
import pty
import re
import select
import signal
import statistics
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

N_VALUES = (20, 40, 80, 120, 320)
B_VALUES = (1, 2, 3, 8, 10)

# PTY يخلي البرنامج يطبع في Terminal ونقدروا ناخذوا القراءات منه.
def measure(n, b, log):
    master, slave = pty.openpty()
    try:
        process = subprocess.Popen(
            ["./produce", str(n), str(b)],
            stdout=slave, stderr=slave, start_new_session=True)
    finally:
        os.close(slave)

    output = bytearray()
    deadline = time.monotonic() + 30
    try:
        while True:
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([master], [], [], left)[0]:
                raise TimeoutError("Program did not finish in 30 seconds")
            try:
                chunk = os.read(master, 4096)
            except OSError as error:
                if error.errno == errno.EIO:  # Child closed the PTY.
                    break
                raise
            if not chunk:
                break
            output.extend(chunk)
            text = chunk.decode("ascii")
            log.write(text)
            sys.stdout.write(text)
            sys.stdout.flush()

        if process.wait(timeout=max(0.1, deadline - time.monotonic())) != 0:
            raise RuntimeError("Program returned a nonzero exit status")
    except BaseException:
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        process.wait()
        raise
    finally:
        os.close(master)

    # نتأكدوا إن كل N رقم انطبعوا، وبعدهم زمنين فقط.
    lines = output.decode("ascii").splitlines()
    if len(lines) != n + 2 or any(
            not re.fullmatch(r"Consumer received: -?\d+", line)
            for line in lines[:n]):
        raise RuntimeError("Incorrect number/order of output lines")
    a = re.fullmatch(r"Time to initialize system: (\d+\.\d+) ms", lines[n])
    t = re.fullmatch(r"Time to transmit data: (\d+\.\d+) ms", lines[n + 1])
    if not a or not t:
        raise RuntimeError("Missing timing measurements")
    return float(a.group(1)), float(t.group(1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=int, nargs="?", default=30)
    parser.add_argument("directory", nargs="?", default="results")
    args = parser.parse_args()
    if args.runs < 30:
        parser.error("At least 30 repetitions per N/B case are required.")
    if not Path("produce").is_file():
        parser.error("Compile first with make or the gcc command in README.md.")

    out = Path(args.directory)
    out.mkdir(parents=True, exist_ok=False)
    info = {
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "distribution": platform.freedesktop_os_release().get("PRETTY_NAME", "Linux"),
        "kernel": platform.release(),
        "architecture": platform.machine(),
        "python": platform.python_version(),
        "output_method": "PTY, with terminal text logged and forwarded to stdout",
        "outer_stdout_is_terminal": sys.stdout.isatty(),
        "runs_per_case": args.runs,
        "N": N_VALUES,
        "B": B_VALUES,
        "sha256": {
            name: hashlib.sha256(Path(name).read_bytes()).hexdigest()
            for name in ("produce.c", "consumer.c", "consumer.h", "experiments.py", "produce")
        }
    }
    rows = []
    with (out / "raw_times.csv").open("w", newline="") as raw, \
         (out / "terminal_output.log").open("w", newline="") as log:
        writer = csv.writer(raw)
        writer.writerow(["N", "B", "trial", "initialization_ms", "transmission_ms"])
        for n in N_VALUES:
            for b in B_VALUES:
                for trial in range(1, args.runs + 1):
                    log.write(f"--- N={n} B={b} trial={trial} ---\n")
                    a, t = measure(n, b, log)
                    row = (n, b, trial, a, t)
                    writer.writerow(row)
                    raw.flush()
                    log.flush()
                    rows.append(row)
                print(f"Completed N={n}, B={b}: {args.runs} runs")

    # الـ Mean و Sample SD محسوبين من القراءات الأصلية.
    with (out / "summary.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["N", "B", "mean_initialization_ms",
                         "mean_transmission_ms", "sample_sd_transmission_ms"])
        for n in N_VALUES:
            for b in B_VALUES:
                group = [row for row in rows if row[:2] == (n, b)]
                writer.writerow([n, b, statistics.mean(r[3] for r in group),
                                 statistics.mean(r[4] for r in group),
                                 statistics.stdev(r[4] for r in group)])

    with (out / "histogram_320_10.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["transmission_ms"])
        writer.writerows([[r[4]] for r in rows if r[:2] == (320, 10)])

    info["completed_utc"] = datetime.now(timezone.utc).isoformat()
    info["total_runs"] = len(rows)
    (out / "run_info.json").write_text(json.dumps(info, indent=2) + "\n")
    print(f"Done: {len(rows)} successful runs. Results: {out}")


if __name__ == "__main__":
    main()
