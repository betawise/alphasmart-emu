# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the binding with only a reset vector and three 68000 instructions."""
from pathlib import Path
import struct
import sys

sys.path.insert(0, sys.argv[1])
from alpha_board import Board, Neo


def machine(model="Neo2"):
    image = bytearray(0x200000 if model == "Neo" else 0x400000)
    struct.pack_into('>II', image, 0, 0x30000, 0x400100)
    struct.pack_into('>HHHH', image, 0x100, 0x7007, 0x2f00, 0x221f, 0x60fe)
    return Board(bytes(image), model)


cpu = machine()
cpu.run(100, [0x400102])
assert cpu.register('PC') == 0x400102 and cpu.register('D0') == 7
cpu.begin_stack(0x2f000, 0x2ffff)
cpu.watch(True, 0x2ffff, 0x2ffff)
cpu.run(100)
assert cpu.end_watch() == (0x2fffe, 7, 65535)
assert cpu.end_stack() == 0x2fffc
assert cpu.ram(0x2fffc, 4) == b'\0\0\0\7'
cpu.restore(0x2fffc, b'\0\0\0\5')
cpu.watch(False, 0x2fffc, 0x2ffff)
cpu.run(100)
assert cpu.end_watch() is not None and cpu.register('D1') == 5
assert cpu.register('SP') == 0x30000
assert len(cpu.display()) == 2390
assert cpu.run(10) >= 10
assert Neo is Board
assert machine("Neo").run(100) >= 100
assert len(Neo(bytes(0x400000)).ram(0, 4)) == 4
try:
    Board(bytes(0x200000), "Neo2")
except ValueError:
    pass
else:
    raise AssertionError("cross-model geometry accepted")
try:
    cpu.ram(0x7ffff, 2)
except IndexError:
    pass
else:
    raise AssertionError('RAM access beyond end')


def fail(*args):
    raise ValueError('tap failure')


cpu = machine()
cpu.tap(True, 0x2fffc, 0x2ffff, fail)
try:
    cpu.run(100)
except ValueError as error:
    assert str(error) == 'tap failure'
else:
    raise AssertionError('missing callback error')
finally:
    cpu.clear_taps()
