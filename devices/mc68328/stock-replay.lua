-- Stock firmware replay; only ioport input is written, never guest RAM/registers.
io.stdout:setvbuf('no')
local machine=manager.machine
local cpu=machine.devices[':maincpu']
local memory=cpu.spaces.program
local screen=machine.screens[':screen']
local case=assert(os.getenv('DRAGONBALL_CASE'))
local directory=assert(os.getenv('DRAGONBALL_OUTPUT'))
local frame=0
local held={}
local release_at=0
local cart_reads=0
local tap=nil
if case=='pls1000-cart' then
 tap=memory:install_read_tap(0x800000,0x83ffff,'cartridge coverage',function() cart_reads=cart_reads+1 end)
end
local function field(name)
 for _,port in pairs(machine.ioport.ports) do
  for _,item in pairs(port.fields) do if item.name==name then return item end end
 end
 error('Missing native input '..name)
end
local function press(name,value)
 local item=field(name);item:set_value(value);held[#held+1]=item
 release_at=frame+10
end
local pen={ [350]={80,80},[450]={80,80},[550]={10,10},[650]={150,150},
            [750]={80,60},[850]={64,153},[950]={128,153},[1500]={24,65},[1700]={95,153} }
local palm_stages={ [300]='welcome',[400]='calibration-instructions',[500]='first-target',
 [600]='second-target',[700]='final-target',[800]='preferences',[900]='setup-complete',
 [1400]='launcher',[1600]='date-book',[1800]='details-dialog' }
local stages=palm_stages
local finish=1800
if case=='m100-wake' then
 stages={[1800]='before-sleep',[2000]='display-off',[2200]='wake-attempt'};finish=2200
elseif case=='pls1000-boot' then
 stages={[600]='early-startup',[1800]='cartridge-prompt'};finish=1800
elseif case=='pls1000-cart' then
 stages={[1800]='cartridge-startup',[2100]='menu',[2300]='answer-a',
         [2500]='page-right',[2700]='answer-b',[2900]='return-menu'};finish=2900
end
local trace=assert(io.open(directory..'/trace.tsv','w'))
trace:write('stage\tframe\tpc\tsr\timr\tisr\tipr\tlcd\tcart_reads\n')
emu.register_frame_done(function()
 local ok,err=pcall(function()
  assert(case~='pls1000-cart' or tap,'missing cartridge read tap')
  frame=frame+1
  if #held>0 and frame>=release_at then
   for _,item in ipairs(held) do item:clear_value() end
   held={}
  end
  if case=='m100-boot-input' or case=='m100-wake' then
   if pen[frame] then
    field('Pen X'):set_value(pen[frame][1]);field('Pen Y'):set_value(pen[frame][2]);press('Pen Button',1)
   end
   -- Preserve the original investigation's physical-key probes. Review the
   -- launcher at 1400: this does not assert that application keys work.
   if frame==1100 then press('Button 1',1) end
   if frame==1300 then press('Button 2',1) end
   if case=='m100-wake' and (frame==1900 or frame==2100) then press('Power',1) end
  elseif case=='pls1000-cart' then
   local buttons={[2000]='Menu',[2200]='A',[2400]='Page Right',[2600]='B',[2800]='Menu'}
   if buttons[frame] then press(buttons[frame],1) end
  end
  local stage=stages[frame]
  if stage then
   screen:snapshot(directory..'/'..stage..'.png')
   trace:write(string.format('%s\t%d\t%x\t%x\t%x\t%x\t%x\t%x\t%d\n',
    stage,frame,cpu.state.PC.value,cpu.state.SR.value,
    memory:read_u32(0xfffff304),memory:read_u32(0xfffff30c),memory:read_u32(0xfffff310),
    memory:read_u8(0xfffffa27),cart_reads));trace:flush()
  end
  if frame==finish then trace:close();print('REPLAY_COMPLETE '..case);machine:exit() end
 end)
 if not ok then print('REPLAY_FAILED '..tostring(err));machine:exit() end
end)
