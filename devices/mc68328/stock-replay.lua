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
local release_time=0
local cart_reads=0
local tap=nil
local header_verified=false
local inputs=assert(io.open(directory..'/inputs.tsv','w'))
inputs:write('button\tstate\temulated_seconds\n')
if case=='pls1000-cart' then
 local header=memory:read_u16(0x800000)
 assert(header==0x5a03,string.format('cartridge byte order/header mismatch: %04x',header))
 header_verified=true
 print(string.format('CPU_CARTRIDGE_HEADER %04x',header))
 -- Sample enough firmware reads to establish startup, then remove the tap
 -- so observing the cartridge does not dominate the rest of the replay.
 tap=memory:install_read_tap(0x800000,0x83ffff,'cartridge coverage',function()
  if cart_reads<4096 then cart_reads=cart_reads+1 end
 end)
end
local function field(name)
 for _,port in pairs(machine.ioport.ports) do
  for _,item in pairs(port.fields) do if item.name==name then return item end end
 end
 error('Missing native input '..name)
end
local function press(name,value)
 assert(#held==0,'overlapping native button presses')
 local item=field(name);item:set_value(value);held[#held+1]={item=item,name=name}
 inputs:write(string.format('%s\t%d\t%.6f\n',name,value,emu.time()));inputs:flush()
 release_at=frame+10
 release_time=emu.time()+1.1
end
local pen={ [350]={80,80},[450]={80,80},[550]={10,10},[650]={150,150},
            [750]={80,60},[850]={64,153},[950]={128,153},[1500]={24,65},[1700]={95,153} }
local stages={ [300]='welcome',[400]='calibration-instructions',[500]='first-target',
 [600]='second-target',[700]='final-target',[800]='preferences',[900]='setup-complete',
 [1400]='launcher',[1600]='date-book',[1800]='details-dialog' }
local finish=1800
if case=='m100-wake' then
 stages={[1800]='before-sleep',[2000]='display-off',[2200]='wake-attempt'};finish=2200
elseif case=='pls1000-boot' then
 stages={[600]='early-startup',[1800]='cartridge-prompt'};finish=1800
end
-- The original MC68328 BIOS samples keys through its one-second RTC IRQ.
-- These holds span one poll and an intervening release poll. Display-frame
-- counts are not an input clock, especially after the LCD is configured.
local cart_actions={
 {2.25,'A'},{6.25,'A'},{10.25,'A'},{14.25,'B'},
 {18.25,'Page Right'},{22.25,'B'},{26.25,'Menu'},{30.25,'D'} }
local cart_stages={
 {1.5,'algebra-title'},{4.5,'lesson-menu'},{8.5,'study-options'},
 {12.5,'question-1'},{16.5,'correct-feedback'},{20.5,'question-2'},
 {24.5,'incorrect-feedback'},{28.5,'study-summary'},{32.5,'return-mode-menu'} }
local next_action,next_stage=1,1
local trace=assert(io.open(directory..'/trace.tsv','w'))
trace:write('stage\tframe\temulated_seconds\tpc\tsr\timr\tisr\tipr\tlcd\tcart_reads\n')
local function capture(stage,now)
 screen:snapshot(directory..'/'..stage..'.png')
 trace:write(string.format('%s\t%d\t%.6f\t%x\t%x\t%x\t%x\t%x\t%x\t%d\n',
  stage,frame,now,cpu.state.PC.value,cpu.state.SR.value,
  memory:read_u32(0xfffff304),memory:read_u32(0xfffff30c),memory:read_u32(0xfffff310),
  memory:read_u8(0xfffffa27),cart_reads));trace:flush()
end
local function complete()
 trace:close();inputs:close();print('REPLAY_COMPLETE '..case);machine:exit()
end
emu.register_frame_done(function()
 local ok,err=pcall(function()
  frame=frame+1
  local now=emu.time()
  if #held>0 and ((case=='pls1000-cart' and now>=release_time) or
                 (case~='pls1000-cart' and frame>=release_at)) then
   for _,entry in ipairs(held) do
    entry.item:clear_value()
    inputs:write(string.format('%s\t0\t%.6f\n',entry.name,now))
   end
   inputs:flush();held={}
  end
  if case=='pls1000-cart' then
   assert(header_verified,'cartridge header was not verified')
   if tap and cart_reads>=4096 then tap:remove();tap=nil end
   local action=cart_actions[next_action]
   if action and now>=action[1] then
    assert(now-action[1]<0.1,'missed cartridge input deadline')
    press(action[2],1);next_action=next_action+1
   end
   local stage=cart_stages[next_stage]
   if stage and now>=stage[1] then
    assert(now-stage[1]<0.1,'missed cartridge capture deadline')
    capture(stage[2],now);next_stage=next_stage+1
    if next_stage>#cart_stages then complete() end
   end
  else
   if case=='m100-boot-input' or case=='m100-wake' then
    if pen[frame] then
     field('Pen X'):set_value(pen[frame][1]);field('Pen Y'):set_value(pen[frame][2]);press('Pen Button',1)
    end
    -- Preserve the investigation's physical-key probes, without asserting
    -- that they successfully switch applications. Review the launcher.
    if frame==1100 then press('Button 1',1) end
    if frame==1300 then press('Button 2',1) end
    if case=='m100-wake' and (frame==1900 or frame==2100) then press('Power',1) end
   end
   if stages[frame] then capture(stages[frame],now) end
   if frame==finish then complete() end
  end
 end)
 if not ok then print('REPLAY_FAILED '..tostring(err));machine:exit() end
end)
