# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Check both generated 68000 STOP handlers with controlled scheduler inputs."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class StopTest(unittest.TestCase):
    def test_slice_and_wakeup(self):
        cpu = Path(os.environ['MAME_SOURCE_ROOT']) / 'src/devices/cpu/m68000'
        handlers = []
        for mode in ('df', 'if'):
            source = (cpu / f'm68000-s{mode}.cpp').read_text()
            start = source.index(f'void m68000_device::stop_i16u_{mode}()')
            handlers.append(source[start:source.index('\n}', start) + 2])
        fixture = r'''
#include <cassert>
struct m68000_device {
    enum { SR_S=0x2000, SR_T=0x8000, SR_CCR=31, SR_SR=0xa700,
           S_PRIVILEDGE=1, S_TRACE=2, IRQ=3, STOP=4 };
    unsigned m_sr=SR_S, m_ir=0x4e72, m_ird=0, m_dbin=SR_S, m_ipc=100, m_au=100;
    unsigned m_pc=102, m_isr=0, m_movemr=0, m_ftu=0;
    int m_int_next_state=0, m_next_state=0, m_inst_state=STOP, m_icount=40;
    bool m_post_run=false, debug=false;
    unsigned level=0;
    struct Decode { int operator[](unsigned) const { return STOP; } } m_decode_table;
    void alu_and(unsigned, unsigned) {}
    void update_user_super() {}
    void update_interrupt() { m_int_next_state=level>((m_sr>>8)&7) ? IRQ : 0; }
    void debugger_wait_hook() {}
    bool debugger_enabled() const { return debug; }
    void stop_i16u_df();
    void stop_i16u_if();
};
'''
        checks = r'''
int main() {
    using Cpu=m68000_device;
    for(auto stop : {&Cpu::stop_i16u_df, &Cpu::stop_i16u_if}) {
        for(int budget=1;budget<=1024;++budget) {
            Cpu c;
            c.m_icount=budget;
            (c.*stop)();
            int expected=budget;
            do { expected-=4; } while(expected>0);
            assert(c.m_icount==expected && c.m_pc==102 && c.m_au==100);
        }
        Cpu c;
        c.level=6; // STOP lowers the mask, exposing a pending request.
        c.m_sr|=0x700;
        (c.*stop)();
        assert(c.m_icount==36 && c.m_int_next_state==Cpu::IRQ);
        (c.*stop)();
        assert(c.m_icount==32 && c.m_inst_state==Cpu::IRQ);
        c=Cpu{};
        c.m_int_next_state=Cpu::IRQ;
        c.m_dbin|=0x700; // Already sampled before the new SR masks it.
        (c.*stop)();
        assert(c.m_icount==36 && c.m_inst_state==Cpu::IRQ);
        for(int variant=0;variant<6;++variant) {
            c=Cpu{};
            if(variant==0) c.m_next_state=Cpu::S_TRACE;
            if(variant==1) c.m_dbin|=Cpu::SR_T;
            if(variant==2) c.m_dbin=0;
            if(variant==3) c.debug=true;
            if(variant==4) c.m_post_run=true;
            if(variant==5) c.m_ipc=98;
            (c.*stop)();
            assert(c.m_icount==36);
        }
        c=Cpu{};
        c.m_sr=0;
        (c.*stop)();
        assert(c.m_icount==40 && c.m_inst_state==Cpu::S_PRIVILEDGE);
    }
}
'''
        with tempfile.TemporaryDirectory(prefix='m68000-stop-') as directory:
            cpp = Path(directory) / 'test.cpp'
            exe = Path(directory) / 'test'
            cpp.write_text('#include <initializer_list>\n' + fixture + '\n'.join(handlers) + checks)
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            cpp, '-o', exe], check=True)
            subprocess.run([exe], check=True)
