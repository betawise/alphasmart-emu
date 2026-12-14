-- Exercise real CPU GPIO registers and the board's D11 wiring, on disposable state.
io.stdout:setvbuf('no')
local machine=manager.machine
local m=machine.devices[':maincpu'].spaces.program
local PE=0xfffff420
local phase,frame=0,0
local function signal(name)
 local f=assert(io.open(name,'w'));f:write('ok\n');f:close()
end
local function requested(name)
 local f=io.open(name,'r');if f then f:close();return true end
end
local function lines(scl,sda)
 m:write_u8(PE,(scl and 0 or 4)+(sda and 0 or 2))
end
local function start() lines(false,true);lines(true,true);lines(true,false);lines(false,false) end
local function stop() lines(false,false);lines(true,false);lines(true,true) end
local function write(value)
 for bit=7,0,-1 do
  local data=(value&(1<<bit))~=0
  lines(false,data);lines(true,data);lines(false,data)
 end
 lines(false,true);lines(true,true)
 local ack=(m:read_u8(PE+1)&2)==0
 lines(false,true);return ack
end
local function command(value) start();assert(write(0x36));assert(write(value));stop() end
local function data(value) start();assert(write(0x34));assert(write(value));stop() end
local function read()
 start();assert(write(0x35))
 local value=0
 for _=1,8 do
  lines(false,true);lines(true,true);value=(value<<1)|((m:read_u8(PE+1)>>1)&1);lines(false,true)
 end
 lines(false,true);lines(true,true);lines(false,true);stop();return value
end
local function configured()
 command(0xf3);data(0x91);data(3)
 command(0xd1);data(0x85);command(0xd8);data(2)
end
emu.register_frame_done(function()
 frame=frame+1
 local ok,err=pcall(function()
  assert(frame<3600,'GPIO test deadline')
  if phase==0 then signal('ready');phase=1 end
  if phase==1 and requested('configure') then
   m:write_u8(PE+1,0);m:write_u8(PE+3,6);lines(true,true)
   assert((m:read_u8(PE+1)&6)==6)
   configured();signal('configured');phase=2
  elseif phase==2 and requested('check') then
   command(0xf4);assert(read()==0 and read()==0x40,'missing host bus-reset interrupt')
   -- Verify actual SDA on output-high during a slave ACK.
   start();assert(write(0x36));assert(write(0xd1));stop()
   start();assert(write(0x34))
   local value=0x80
   for bit=7,0,-1 do local d=(value&(1<<bit))~=0;lines(false,d);lines(true,d);lines(false,d) end
   lines(false,true);m:write_u8(PE+1,2);m:write_u8(PE,6);m:write_u8(PE,2)
   assert((m:read_u8(PE+1)&2)==0,'output-high SDA ignored the D11 ACK')
   m:write_u8(PE,6);m:write_u8(PE+1,0);lines(false,true);stop()
   -- Drive/release using DATA and SELECT alone, without the old PEDIR tap.
   m:write_u8(PE,6);m:write_u8(PE+1,6);assert((m:read_u8(PE+1)&6)==6)
   m:write_u8(PE+1,0);assert((m:read_u8(PE+1)&6)==0)
   m:write_u8(PE+3,0);m:write_u8(PE+3,6);lines(true,true)
   configured();signal('passed');phase=3
  elseif phase==3 and requested('exit') then machine:exit() end
 end)
 if not ok then print('FAIL GPIO '..tostring(err));signal('failed');machine:exit() end
end)
