-- Headless regression: low Fxxx SRAM must not alias high VZ peripherals.
local machine=manager.machine
local cpu=machine.devices[':maincpu'];local m=cpu.spaces.program
local frame,system_seen=0,false
emu.register_frame_done(function()
 frame=frame+1
 local pc=cpu.state.PC.value
 if pc>=0x410000 and pc<0x470000 then system_seen=true end
 if frame==150 then
  assert(system_seen,'original boot never sampled System 3')
  m:write_u32(0xf412,0x11223344);m:write_u32(0xf416,0x55667788)
  assert(m:read_u32(0xf412)==0x11223344,'dialog pointer storage is not SRAM')
  assert(m:read_u32(0xf416)==0x55667788,'region pointer storage is not SRAM')
  m:write_u8(0xfffff408,0x36)
  m:write_u8(0xf408,0x81)
  assert(m:read_u8(0xfffff408)==0x36,'low SRAM write altered high GPIO')
  assert(m:read_u8(0xf408)==0x81,'GPIO alias hid low SRAM')
  local bytes={0x11,0xfc,0,0x5a,0xf4,8,0x13,0xfc,0,0xa5,0,0,0xf4,8,0x60,0xfe}
  for i,v in ipairs(bytes)do m:write_u8(0x70000+i-1,v)end
  cpu.state.SR.value=0x2700;cpu.state.PC.value=0x70000
 elseif frame==152 then
  assert(m:read_u8(0xfffff408)==0x5a,'absolute-short operand did not address high GPIO')
  assert(m:read_u8(0xf408)==0xa5,'absolute-long low operand did not address SRAM')
  print('PASS low Fxxx SRAM, high GPIO, native short/long addressing, and sampled System 3 boot')
  machine:exit()
 end
end)
