"""Isolate failed Unicorn runs so later tests still execute."""

import os
import struct
import subprocess
from contextlib import nullcontext
from pathlib import Path

RESULT_BYTES = 42 * 4


def run_batch(cases, destination, changes):
    Path("batch.bin").write_bytes(b"".join(cases))
    environment = dict(os.environ, SST_INPUT="batch.bin", SST_OUTPUT="batch.out")
    if changes:
        environment['SST_CHANGES'] = 'batch.delta'
    try:
        result = subprocess.run(["./unicorn-probe"], env=environment, timeout=60)
        if result.returncode == 0:
            records = Path("batch.out").read_bytes()
            if len(records) != RESULT_BYTES * len(cases):
                raise ValueError("Incomplete output")
            if changes:
                changes.write(Path('batch.delta').read_bytes())
            destination.write(records)
            return
        failure = result.returncode
    except subprocess.TimeoutExpired:
        failure = "timeout"
    if len(cases) == 1:
        print("Unicorn did not complete case", destination.tell() // RESULT_BYTES, failure)
        destination.write(b"\xff" * RESULT_BYTES)
        return
    midpoint = len(cases) // 2
    run_batch(cases[:midpoint], destination, changes)
    run_batch(cases[midpoint:], destination, changes)


def read_case(source):
    record = bytearray()
    for state in range(2):
        header = source.read(80)
        count = struct.unpack_from("<I", header, 76)[0]
        record.extend(header)
        record.extend(source.read(5 * count))
    return record


if __name__ == "__main__":
    extended = os.environ.get("SEMANTIC_AUDIT") == "1"
    with (
        open("cases.bin", "rb") as source,
        open("unicorn.out", "wb") as output,
        (open("unicorn.delta", "wb") if extended else nullcontext()) as changes,
    ):
        for family in range(127):
            batch = [read_case(source) for index in range(2500)]
            run_batch(batch, output, changes)
        if source.read(1):
            raise ValueError("Unexpected trailing inputs")
