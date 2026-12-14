-- Observe unmodified m100 firmware after its hardware-ID probe.
-- No guest register, RAM, or firmware writes.
io.stdout:setvbuf('no')
local machine=manager.machine
local cpu=machine.devices[':maincpu']
local memory=cpu.spaces.program
local frame=0
local saw_probe=false
local probe_error=nil
local tap=memory:install_read_tap(0xfffff418,0xfffff419,'hardware ID probe',function(address,data,mask)
 if (mask&255)==0 then return end
 local direction,select=memory:read_u8(0xfffff430),memory:read_u8(0xfffff433)
 if (direction&select&4)==0 then return end
 saw_probe=true
 local index=assert(machine.devices[':'].items['0/m_hardware_id_asserted'])
 if emu.item(index):read(0)==0 then probe_error='G2 selection did not assert hardware-ID mux' end
 if (data&15)~=10 then probe_error='hardware-ID read did not return inverted m100 ID 0x05' end
end)
emu.register_frame_done(function()
 frame=frame+1
 if frame~=300 then return end
 local ok,err=pcall(function()
  assert(cpu.shortname=='mc68ez328')
  assert(saw_probe,'firmware hardware-ID probe not observed')
  assert(not probe_error,probe_error)
  local G,D=0xfffff430,0xfffff418
  local direction,select=memory:read_u8(G),memory:read_u8(G+3)
  assert((direction&select&4)==0,'firmware still driving hardware-ID request')
  local index=assert(machine.devices[':'].items['0/m_hardware_id_asserted'])
  assert(emu.item(index):read(0)==0,'G2 release left hardware-ID mux asserted')
  assert((memory:read_u8(D)&15)==0,'firmware not reading keyboard inputs')
  assert((memory:read_u8(D+1)&15)==0,'idle keyboard still reports hardware ID')
  print('PASS stock m100 GPIO: G2 selection reads ID and release restores keyboard')
 end)
 if not ok then print('FAIL stock m100 GPIO: '..tostring(err)) end
 machine:exit()
end)
