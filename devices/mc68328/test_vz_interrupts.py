# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Exercise the Neo driver's actual CPU-line dispatcher and VZ controller."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class VzInterruptTest(unittest.TestCase):
    def test_line_transitions(self):
        skeleton = Path(os.environ['MAME_SOURCE_ROOT']) / 'src/mame/skeleton'
        source = (skeleton / 'alphasneo.cpp').read_text()
        start = source.index('void alphasneo_state::update_vz_irq(')
        end = source.index('void alphasneo_state::update_usb_irq(', start)
        fixture = r'''
#include "neo_vz_core.h"
#include <cassert>
using u8 = uint8_t;
constexpr int ASSERT_LINE=1, CLEAR_LINE=0;
bool BIT(u8 value, unsigned bit) { return value & (1U << bit); }
struct Cpu {
    bool lines[7]{};
    int calls=0;
    void set_input_line(unsigned level, int state) {
        assert(level >= 1 && level <= 6);
        ++calls;
        lines[level]=state;
    }
};
struct alphasneo_state {
    neo::vz_core m_vz;
    u8 m_irq_levels=0;
    Cpu cpu;
    Cpu *m_cpu=&cpu;
    void update_vz_irq(bool force=false);
};
'''
        checks = r'''
int main() {
    alphasneo_state board;
    auto& cpu=board.cpu;
    auto& vz=board.m_vz;
    board.update_vz_irq(true);
    assert(cpu.calls==6);
    for(int i=0;i<32768;++i) {
        vz.advance_clk32();
        board.update_vz_irq();
    }
    assert(cpu.calls==6);
    vz.set_pending(0x140,true); // keyboard and INT0 share level 4
    board.update_vz_irq();
    assert(cpu.calls==6);
    vz.write_word(0xf306,0,0x160);
    board.update_vz_irq();
    assert(cpu.calls==7 && cpu.lines[4]);
    vz.write_word(0xf306,0x100,0x100);
    board.update_vz_irq();
    assert(cpu.calls==7 && cpu.lines[4]);
    vz.set_pending(0x40,false);
    board.update_vz_irq();
    assert(cpu.calls==8 && !cpu.lines[4]);
    vz.write_word(0xf306,0,0x100);
    board.update_vz_irq();
    assert(cpu.calls==9 && cpu.lines[4]);
    vz.set_pending(0x20,true); // timer 2 initially routes to level 3
    board.update_vz_irq();
    assert(cpu.calls==10 && cpu.lines[3]);
    vz.write_word(0xf314,4,7);
    board.update_vz_irq();
    assert(cpu.calls==11 && !cpu.lines[3] && cpu.lines[4]);
    vz.write_word(0xf314,6,7);
    board.update_vz_irq();
    assert(cpu.calls==12 && cpu.lines[6] && cpu.lines[4]);
    vz.reset();
    board.update_vz_irq(true);
    assert(cpu.calls==18 && !cpu.lines[4] && !cpu.lines[6]);
}
'''
        with tempfile.TemporaryDirectory(prefix='vz-irq-') as directory:
            cpp = Path(directory) / 'test.cpp'
            exe = Path(directory) / 'test'
            cpp.write_text(fixture + source[start:end] + checks)
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I', skeleton, cpp, '-o', exe], check=True)
            subprocess.run([exe], check=True)
