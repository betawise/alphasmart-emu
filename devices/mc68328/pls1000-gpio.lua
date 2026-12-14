-- Synthetic idle ROM; exercise the actual PLS1000 keyboard callbacks.
io.stdout:setvbuf('no')
local machine=manager.machine
local memory=machine.devices[':maincpu'].spaces.program
local frame=0
local function write(a,v) memory:write_u8(a,v) end
local function read(a) return memory:read_u8(a) end
emu.register_frame_done(function()
 frame=frame+1
 if frame==1 then
  machine.ioport.ports[':LEFT'].fields['B']:set_value(1)
  machine.ioport.ports[':RIGHT'].fields['Page Right']:set_value(1)
 elseif frame==3 then
  local ok,err=pcall(function()
   local J,D=0xfffff438,0xfffff418
   write(D,0);write(J+3,255);write(J,255);write(J+1,252)
   assert((read(D+1)&3)==3,'both keyboard banks not selected')
   write(J+1,253);assert((read(D+1)&3)==2,'left bank not selected')
   write(J,0);assert((read(D+1)&3)==0,'direction release did not deselect banks')
   write(J,255);assert((read(D+1)&3)==2,'preloaded J output not enabled')
   write(J+3,0);assert((read(D+1)&3)==0,'mux release did not deselect banks')
   write(J+3,255);assert((read(D+1)&3)==2,'mux did not enable preloaded bank')
   write(J+1,254);assert((read(D+1)&3)==1,'right bank not selected')
   print('PASS PLS1000 synthetic-ROM GPIO: J selection/release and D keyboard input')
  end)
  if not ok then print('FAIL PLS1000 '..tostring(err)) end
  machine:exit()
 end
end)
