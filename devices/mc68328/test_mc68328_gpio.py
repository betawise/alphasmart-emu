# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Compile production GPIO handlers for every implemented port and check the manuals' pin contract.

MC68328 UM section 7; MC68EZ328 UM sections 3.2.1 and 7.
No AlphaSmart driver or private firmware is required.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


class GPIOTest(unittest.TestCase):
    def test_shared_direction_selection_and_pin_readback(self):
        root = Path(os.environ['MAME_SOURCE_ROOT'])
        source = (root/'src/devices/machine/mc68328.cpp').read_text()
        source = source[source.index('void mc68328_base_device::update_gpio_outputs('):
                        source.index('//  PWM hardware - Standard MC68328')]
        source = re.sub(r'void mc68328_base_device::port_d_in_w\(.*?\n}\n', '', source, flags=re.S)
        original = (root/'src/devices/machine/mc68328.cpp').read_text()
        source += re.search(r'void mc68ez328_device::scr_w\(.*?\n}', original, re.S).group()
        header = (root/'src/devices/machine/mc68328.h').read_text()
        accessors = {ports: '\n'.join(re.findall(
            rf'(?:template <int Line> )?auto out_port_[{ports}]\(\) \{{[^}}]+\}}', header))
            for ports in ['abcdefg', 'jkm']}
        for ports, methods_text in accessors.items():
            self.assertEqual(len(methods_text.splitlines()), 2 * len(ports))
        methods = re.findall(r'^(void|u8) (mc68328_base_device|mc68328_device|mc68ez328_device)::(\w+)\(([^)]*)\)', source, re.M)
        declarations = {cls: '\n'.join(f'{ret} {name}({args});' for ret, owner, name, args in methods if owner == cls)
                        for cls in ['mc68328_base_device', 'mc68328_device', 'mc68ez328_device']}
        fixture = r'''
#include <array>
#include <cassert>
#include <cstdint>
#include <functional>
#include <vector>
using u8=uint8_t;
#define BIT(x,n) (((x)>>(n))&1)
#define LOGMASKED(...)
struct callback {
    std::function<int()> input;
    std::function<void(int)> output;
    int calls=0, last=-1;
    auto bind() { return std::ref(*this); }
    bool isunset() const { return !input; }
    int operator()() { return input(); }
    void operator()(int state) { ++calls;last=state;if(output)output(state); }
};
struct devcb_write8 {
    std::function<void(u8)> output;
    int calls=0, last=-1;
    auto bind() { return std::ref(*this); }
    void operator()(u8 levels) { ++calls;last=levels;if(output)output(levels); }
};
struct devcb_read_line {template<unsigned N> using array=std::array<callback,N>;};
struct devcb_write_line {template<unsigned N> using array=std::array<callback,N>;};
class mc68328_base_device {
public:
    static constexpr int INT_KBDINTS=0;
    static constexpr u8 SCR_WDTH8=1;
    std::vector<std::pair<int,int>> interrupts;
    void set_interrupt_line(int bit,int state) {interrupts.emplace_back(bit,state);}
    void scr_w(u8) {}
    u8 m_pdirqedge=0,m_pdpol=0,m_pdirqen=0;
    u8 m_padir=0,m_padata=0,m_pasel=0,m_papuen=0;
    devcb_write8 m_out_port_a_byte_cb;
    devcb_write_line::array<8> m_out_port_a_cb;
    devcb_read_line::array<8> m_in_port_a_cb;
    u8 m_pbdir=0,m_pbdata=0,m_pbsel=0,m_pbpuen=0;
    devcb_write8 m_out_port_b_byte_cb;
    devcb_write_line::array<8> m_out_port_b_cb;
    devcb_read_line::array<8> m_in_port_b_cb;
    u8 m_pcdir=0,m_pcdata=0,m_pcsel=0,m_pcpuen=0;
    devcb_write8 m_out_port_c_byte_cb;
    devcb_write_line::array<8> m_out_port_c_cb;
    devcb_read_line::array<8> m_in_port_c_cb;
    u8 m_pddir=0,m_pddata=0,m_pdsel=0,m_pdpuen=0;
    devcb_write8 m_out_port_d_byte_cb;
    devcb_write_line::array<8> m_out_port_d_cb;
    devcb_read_line::array<8> m_in_port_d_cb;
    u8 m_pedir=0,m_pedata=0,m_pesel=0,m_pepuen=0;
    devcb_write8 m_out_port_e_byte_cb;
    devcb_write_line::array<8> m_out_port_e_cb;
    devcb_read_line::array<8> m_in_port_e_cb;
    u8 m_pfdir=0,m_pfdata=0,m_pfsel=0,m_pfpuen=0;
    devcb_write8 m_out_port_f_byte_cb;
    devcb_write_line::array<8> m_out_port_f_cb;
    devcb_read_line::array<8> m_in_port_f_cb;
    u8 m_pgdir=0,m_pgdata=0,m_pgsel=0,m_pgpuen=0;
    devcb_write8 m_out_port_g_byte_cb;
    devcb_write_line::array<8> m_out_port_g_cb;
    devcb_read_line::array<8> m_in_port_g_cb;
    u8 m_pjdir=0,m_pjdata=0,m_pjsel=0,m_pjpuen=0;
    devcb_write8 m_out_port_j_byte_cb;
    devcb_write_line::array<8> m_out_port_j_cb;
    devcb_read_line::array<8> m_in_port_j_cb;
    u8 m_pkdir=0,m_pkdata=0,m_pksel=0,m_pkpuen=0;
    devcb_write8 m_out_port_k_byte_cb;
    devcb_write_line::array<8> m_out_port_k_cb;
    devcb_read_line::array<8> m_in_port_k_cb;
    u8 m_pmdir=0,m_pmdata=0,m_pmsel=0,m_pmpuen=0;
    devcb_write8 m_out_port_m_byte_cb;
    devcb_write_line::array<8> m_out_port_m_cb;
    devcb_read_line::array<8> m_in_port_m_cb;
'''
        checks = r'''
int main() {
    // Both variants use these exact common handlers; real CPU types are also
    // exercised through Palm III and IIIc in gpio-registers.py.
    for(bool port_f : {false,true}) {
        mc68328_base_device c;
        auto &outputs=port_f?c.m_out_port_f_cb:c.m_out_port_e_cb;
        auto &inputs=port_f?c.m_in_port_f_cb:c.m_in_port_e_cb;
        auto dir=[&](u8 v) {if(port_f)c.pfdir_w(v);else c.pedir_w(v);};
        auto select=[&](u8 v) {if(port_f)c.pfsel_w(v);else c.pesel_w(v);};
        auto data=[&](u8 v) {if(port_f)c.pfdata_w(v);else c.pedata_w(v);};
        auto bias=[&](u8 v) {if(port_f)c.pfpuen_w(v);else c.pepuen_w(v);};
        auto read=[&] {return port_f?c.pfdata_r():c.pedata_r();};
        data(0);select(6);dir(2);
        assert(outputs[1].last==0 && outputs[2].last==1);
        dir(0);assert(outputs[1].last==1); // stop driving low
        dir(6);select(0);
        assert(outputs[1].last==1 && outputs[2].last==1);
        select(6);assert(outputs[1].last==0 && outputs[2].last==0);
        // Preload the latch in either order before enabling GPIO output.
        dir(0);data(6);dir(6);assert(outputs[1].last==1 && outputs[2].last==1);
        select(0);data(0);select(6);assert(outputs[1].last==0 && outputs[2].last==0);
        // No pin callback: output latch wins over disabled input bias.
        bias(0);data(6);assert((read()&6)==6);
        data(0);assert((read()&6)==0);
        // External low can pull an output-high line low. A locally driven
        // low remains low even when the external side is released/high.
        inputs[1].input=[] {return 0;};inputs[2].input=[] {return 1;};
        data(6);assert((read()&6)==4);
        data(0);assert((read()&6)==0);
        dir(0);assert((read()&6)==4);
        inputs[1].input={};inputs[2].input={};
        bias(2);assert((read()&6)==2);
        // Callback high denotes released drive, not a fictitious pull-up.
        assert(outputs[1].last==1 && outputs[2].last==1);
        bias(0);assert((read()&6)==0);
        select(0);assert(read()==0); // dedicated-function mux handling unchanged
    }
}
'''
        # Exercise each production handler, including the original-only J/K/M.
        port_checks = ''
        for port in 'abcdefgjkm':
            select = f'c.p{port}sel_w(v);' if port != 'd' else '(void)v;'
            bias = f'c.p{port}puen_w(v);' if port in 'defgkm' else '(void)v;'
            port_checks += f"""
    {{
        mc68328_device c;
        auto &outputs=c.m_out_port_{port}_cb;
        auto &inputs=c.m_in_port_{port}_cb;
        auto dir=[&](u8 v) {{c.p{port}dir_w(v);}};
        auto select=[&](u8 v) {{{select}}};
        auto bias=[&](u8 v) {{{bias}}};
        auto data=[&](u8 v) {{c.p{port}data_w(v);}};
        auto read=[&] {{return c.p{port}data_r();}};
        data(0);select(6);dir(6);
        assert(outputs[1].last==0 && outputs[2].last==0);
        dir(0);assert(outputs[1].last==1 && outputs[2].last==1);
        data(6);dir(6);assert(outputs[1].last==1 && outputs[2].last==1);
        bias(0);assert((read()&6)==6);
        inputs[1].input=[] {{return 0;}};inputs[2].input=[] {{return 1;}};
        assert((read()&6)==4);data(0);assert((read()&6)==0);
        dir(0);assert((read()&6)==4);
"""
            if port != 'd':
                port_checks += f"""
        dir(6);select(0);assert(outputs[1].last==1 && outputs[2].last==1);
        assert(read()==0);select(6);assert(outputs[1].last==0 && outputs[2].last==0);
"""
            if port in 'defgkm':
                port_checks += 'inputs[1].input={};inputs[2].input={};dir(0);bias(2);assert((read()&6)==2);\n'
            port_checks += f"""
        // Bind the real header overloads; whole-port notification is once
        // per register update, with both changed pins already represented.
        auto &whole=c.out_port_{port}().get();
        assert(&whole==&c.m_out_port_{port}_byte_cb);
        assert(&c.out_port_{port}<1>().get()==&outputs[1]);
        inputs[1].input={{}};inputs[2].input={{}};
        select(0xff);dir(0xff);
        for(u8 pattern : {{0xa5,0x5a}}) {{
            int count=whole.calls;data(pattern);
            assert(whole.calls==count+1 && whole.last==pattern);
            for(int bit=0;bit<8;++bit) assert(outputs[bit].last==BIT(pattern,bit));
        }}
        dir(0);select(0xff);data(0);
        std::vector<u8> vectors;
        whole.output=[&](u8 levels) {{vectors.push_back(levels);}};
        int bit_calls=0;
        outputs[1].output=[&](int) {{++bit_calls;assert(vectors.back()==whole.last);}};
        outputs[2].output=outputs[1].output;
        dir(6);
        assert(vectors==std::vector<u8>{{u8(~6)}} && bit_calls==2);
        vectors.clear();bit_calls=0;
        data(6);
        assert(vectors==std::vector<u8>{{255}} && bit_calls==2);
        vectors.clear();bit_calls=0;
        data(0);
        assert(vectors==std::vector<u8>{{u8(~6)}} && bit_calls==2);
        vectors.clear();bit_calls=0;
        dir(0);
        assert(vectors==std::vector<u8>{{255}} && bit_calls==2);
        vectors.clear();bit_calls=0;
        dir(0); // unchanged direction produces neither callback form
        assert(vectors.empty() && bit_calls==0);
"""
            if port != 'd':
                port_checks += """
        dir(6);vectors.clear();bit_calls=0;
        select(0);
        assert(vectors==std::vector<u8>{255} && bit_calls==2);
        vectors.clear();bit_calls=0;
        select(6);
        assert(vectors==std::vector<u8>{u8(~6)} && bit_calls==2);
        vectors.clear();bit_calls=0;
        select(6);
        assert(vectors.empty() && bit_calls==0);
"""
            port_checks += '    }\n'
        port_checks += r'''
    {
        mc68328_device c;
        c.m_pdirqedge=5;c.pddata_w(0xff);
        assert((c.interrupts==std::vector<std::pair<int,int>>{{0,0},{2,0}}));
        c.interrupts.clear();c.pddir_w(0xff);
        assert(c.interrupts.empty()); // direction is not an IRQ acknowledge
    }
    {
        mc68ez328_device c;
        c.padata_w(0);c.padir_w(6);
        std::vector<u8> vectors;
        c.out_port_a().get().output=[&](u8 levels) {vectors.push_back(levels);};
        c.scr_w(1);
        assert(vectors==std::vector<u8>{u8(~6)});vectors.clear();
        assert(c.m_out_port_a_cb[1].last==0 && c.m_out_port_a_cb[2].last==0);
        c.scr_w(0);
        assert(vectors==std::vector<u8>{255});vectors.clear();
        c.scr_w(0);assert(vectors.empty());
        assert(c.m_out_port_a_cb[1].last==1 && c.m_out_port_a_cb[2].last==1);
        assert(c.padata_r()==0);
    }
'''
        checks = checks.rsplit('}', 1)[0] + port_checks + '}\n'
        with tempfile.TemporaryDirectory(prefix='mc68328-gpio-') as directory:
            cpp=Path(directory)/'test.cpp';exe=Path(directory)/'test'
            cpp.write_text(fixture+accessors['abcdefg']+'\n'+declarations['mc68328_base_device']+'\n};\n'+''.join('class '+cls+' : public mc68328_base_device {public:\n'+(accessors['jkm']+'\n' if cls=='mc68328_device' else '')+declarations[cls]+'\n};\n' for cls in ['mc68328_device','mc68ez328_device'])+source+checks)
            subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
