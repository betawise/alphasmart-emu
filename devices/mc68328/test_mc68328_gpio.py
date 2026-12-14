# SPDX-FileCopyrightText: 2026 Alpaxo Systems
# SPDX-License-Identifier: BSD-3-Clause
"""Exercise production EZ328 GPIO handlers, including a real D11 I2C peer.

MC68EZ328 UM 7.1 and 7.2.5: direction/select changes drive the preloaded
latch, and data reads report the actual pin. Legacy 68328 behavior is retained.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


class GPIOTest(unittest.TestCase):
    def test_direction_selection_and_pin_readback(self):
        root = Path(os.environ['MAME_SOURCE_ROOT'])
        source = (root/'src/devices/machine/mc68328.cpp').read_text()
        source = source[source.index('void mc68328_base_device::pedir_w('):
                        source.index('void mc68328_base_device::pgdir_w(')]
        header = (root/'src/devices/machine/mc68328.h').read_text()
        getter = re.search(r'u8 port_e_output\(\) const \{[^}]+\}', header)
        self.assertIsNotNone(getter, 'missing atomic GPIO drive-level accessor')
        declarations = '\n'.join(re.sub(r'mc68328_base_device::', '', line) + ';'
                                 for line in source.splitlines()
                                 if re.match(r'(void|u8) mc68328_base_device::', line))
        # Strip inline register-address comments from method declarations.
        declarations = '\n'.join(line.split(' //')[0].rstrip(';')+';'
                                 for line in declarations.splitlines())
        fixture = r'''
#include <cassert>
#include <cstdint>
#include <functional>
#include "alphasmart_usb.h"
using u8=uint8_t;
#define BIT(x,n) (((x)>>(n))&1)
#define LOGMASKED(...)
constexpr int MC68EZ328=1;
struct callback {
    std::function<int()> input;
    std::function<void(int)> output;
    int calls=0, last=-1;
    bool isunset() const { return !input; }
    int operator()() { return input(); }
    void operator()(int state) { ++calls; last=state; if(output)output(state); }
};
class mc68328_base_device {
public:
    bool ez=true;
    int type() const { return ez ? MC68EZ328 : 0; }
    u8 m_pedir=0, m_pedata=0, m_pesel=0, m_pepuen=0;
    u8 m_pfdir=0, m_pfdata=0, m_pfsel=0, m_pfpuen=0;
    callback m_out_port_e_cb[8],m_in_port_e_cb[8];
    callback m_out_port_f_cb[8],m_in_port_f_cb[8];
'''
        checks = r'''
int main() {
    mc68328_base_device c;
    c.pedata_w(0); // preload low while inputs
    c.pesel_w(6);
    assert(c.m_out_port_e_cb[1].last==1 && c.m_out_port_e_cb[2].last==1);
    c.pedir_w(2);
    assert(c.m_out_port_e_cb[1].last==0 && c.m_out_port_e_cb[2].last==1);
    c.pedir_w(0);
    assert(c.m_out_port_e_cb[1].last==1);
    c.pedir_w(6);
    c.pesel_w(0);
    assert(c.m_out_port_e_cb[1].last==1 && c.m_out_port_e_cb[2].last==1);
    c.pesel_w(6);
    assert(c.m_out_port_e_cb[1].last==0 && c.m_out_port_e_cb[2].last==0);
    c.pedata_w(6); // output high, with no external input or pull-up
    assert((c.pedata_r()&6)==6);
    c.m_in_port_e_cb[1].input=[] {return 0;};
    c.m_in_port_e_cb[2].input=[] {return 1;};
    assert((c.pedata_r()&6)==4); // external SDA low wins
    c.pedata_w(0);
    assert((c.pedata_r()&6)==0); // driving low wins over external high
    c.pedir_w(0);
    assert((c.pedata_r()&6)==4);
    c.m_in_port_e_cb[1].input={}; c.m_in_port_e_cb[2].input={};
    c.pepuen_w(2);
    assert((c.pedata_r()&6)==2);
    c.pesel_w(0); assert(c.pedata_r()==0);

    c.pfdata_w(4); c.pfsel_w(4); // preload while input: no drive yet
    assert(c.m_out_port_f_cb[2].calls==0);
    c.pfdir_w(4); assert(c.m_out_port_f_cb[2].last==1);
    c.pfdata_w(0); assert(c.m_out_port_f_cb[2].last==0);
    c.pfsel_w(0); c.pfdata_w(4);
    c.pfsel_w(4); assert(c.m_out_port_f_cb[2].last==1);

    mc68328_base_device legacy; legacy.ez=false;
    legacy.pesel_w(6); legacy.pedir_w(6);
    assert(legacy.m_out_port_e_cb[1].calls==0);
    legacy.pedata_w(6); legacy.m_in_port_e_cb[1].input=[] {return 0;};
    assert((legacy.pedata_r()&6)==6);
    legacy.pfdata_w(4); legacy.pfdir_w(4); legacy.pfsel_w(4);
    assert(legacy.m_out_port_f_cb[2].calls==0);
    legacy.pfdata_w(0); assert(legacy.m_out_port_f_cb[2].last==0);

    // Board consumes a single updated drive vector, never sequential partial
    // values when one register changes both SDA and SCL.
    mc68328_base_device cpu;
    alphasmart_usb_chip chip;
    auto pins=[&](int) {auto p=cpu.port_e_output();chip.lines(BIT(p,2),BIT(p,1));};
    cpu.m_out_port_e_cb[1].output=pins;cpu.m_out_port_e_cb[2].output=pins;
    cpu.m_in_port_e_cb[1].input=[&] {return chip.sda_r();};
    cpu.pesel_w(6);cpu.pedata_w(0);
    auto lines=[&](bool scl,bool sda) {cpu.pedir_w((scl?0:4)|(sda?0:2));};
    auto start=[&] {lines(0,1);lines(1,1);lines(1,0);lines(0,0);};
    auto stop=[&] {lines(0,0);lines(1,0);lines(1,1);};
    auto write=[&](u8 value) {
        for(int bit=7;bit>=0;--bit) {bool d=BIT(value,bit);lines(0,d);lines(1,d);lines(0,d);}
        lines(0,1);lines(1,1);bool ack=!(cpu.pedata_r()&2);lines(0,1);return ack;
    };
    start();assert(write(0x36));assert(write(0xd1));stop();
    start();assert(write(0x34));assert(write(0x80));stop();assert(chip.address==0x80);
    start();assert(!write(0x37));stop();
    // Latch and mux changes also reach the peer, without a direction write.
    cpu.pedir_w(6);cpu.pedata_w(6);assert((cpu.pedata_r()&6)==6);
    cpu.pedata_w(0);assert(cpu.port_e_output()==uint8_t(~6));
    cpu.pesel_w(0);assert(cpu.port_e_output()==255);
}
'''
        with tempfile.TemporaryDirectory(prefix='mc68328-gpio-') as directory:
            cpp = Path(directory)/'test.cpp'
            exe = Path(directory)/'test'
            cpp.write_text(fixture + getter.group() + '\n' + declarations + '\n};\n' + source + checks)
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(root/'src/mame/skeleton'), str(cpp), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
