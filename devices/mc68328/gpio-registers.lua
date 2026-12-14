-- Native MC68328/EZ328 GPIO registers and Palm ADC callback assertions.
-- Fresh disposable machine; no firmware calls, ROM patches or user session.
io.stdout:setvbuf('no')
local machine=manager.machine
local cpu=machine.devices[':maincpu']
local memory=cpu.spaces.program
local ran=false
local function write(address,value) memory:write_u8(address,value) end
local function read(address) return memory:read_u8(address) end
local function item(name)
 local root=assert(machine.devices[':'])
 local index=assert(root.items['0/'..name],'missing board save item '..name)
 return emu.item(index):read(0)
end
local function csn() return item('m_adc_csn') end
emu.register_frame_done(function()
 if ran then return end;ran=true
 local ok,err=pcall(function()
  assert(cpu.shortname==os.getenv('GPIO_CPU'),'wrong CPU model '..cpu.shortname)
  if os.getenv('GPIO_SYSTEM')~='palmm100' then
  local E=0xfffff420
  write(E+3,0x80);write(E+2,0);write(E,0);write(E+1,0x80)
  assert((read(E+1)&0x80)==0,'input exposed the preloaded latch')
  write(E,0x80);assert((read(E+1)&0x80)==0x80,'output-high needs no pull-up')
  write(E+1,0);assert((read(E+1)&0x80)==0)
  write(E,0);write(E+2,0x80);assert((read(E+1)&0x80)==0x80)
  end
  -- CSN on PF7 is independently observed in the actual Palm peripheral,
  -- rather than inferred just from reading the CPU's latch back.
  local F=0xfffff428
  if cpu.shortname=='mc68328' then
   write(F+3,0x80);write(F,0x80);write(F+1,0x80);assert(csn()==1)
   write(F,0);write(F+1,0);assert(csn()==1,'GPIO input did not release CSN')
   write(F,0x80);assert(csn()==0,'direction did not drive the preloaded low')
   write(F+3,0);assert(csn()==1,'GPIO deselection did not release CSN')
   write(F+3,0x80);assert(csn()==0,'selection did not drive the preloaded low')
   write(F+2,0);write(F+1,0x80);assert((read(F+1)&0x80)==0x80)
   write(F,0);assert((read(F+1)&0x80)==0,'released callback invented a pull-up')
   write(F+2,0x80);assert((read(F+1)&0x80)==0x80)
  else
   -- IIIc uses an independent ADC interface. PF7 is its high/released
   -- sync-port input, bound by the actual board, so exercise pin readback.
   write(F+3,0x80);write(F+2,0);write(F,0);write(F+1,0)
   assert((read(F+1)&0x80)==0x80,'missing external sync-port level')
   write(F,0x80);assert((read(F+1)&0x80)==0,'local output low lost to external high')
   write(F+1,0x80);assert((read(F+1)&0x80)==0x80)
   write(F,0);assert((read(F+1)&0x80)==0x80)
  end
  -- Real EZ Palm board consumers: C keyboard rows, D columns, B ADC,
  -- G hardware ID. Check state outside the CPU rather than only latches.
  if cpu.shortname=='mc68ez328' then
   local B,C,D,G=0xfffff408,0xfffff410,0xfffff418,0xfffff430
   if os.getenv('GPIO_SYSTEM')=='palmm100' then
    C=B
   end
   local rows=os.getenv('GPIO_SYSTEM')=='palmm100' and 0x4a or 7
   write(C+3,rows);write(C,rows);write(C+1,0);assert(item('m_key_row_mask')==7)
   write(C,0);assert(item('m_key_row_mask')==0,'C release did not reach keyboard')
   write(C,rows);assert(item('m_key_row_mask')==7)
   write(C+3,0);assert(item('m_key_row_mask')==0,'C mux release did not reach keyboard')
   write(D,15);write(D+1,0);assert((item('m_key_col_mask')&15)==0)
   write(D,0);assert((item('m_key_col_mask')&15)==15,'D release did not reach keyboard')
   write(D,15);assert((item('m_key_col_mask')&15)==0)
   local A,mask=B,2
   if os.getenv('GPIO_SYSTEM')=='palmm100' then A,mask=G,32 end
   write(A+3,mask);write(A,mask);write(A+1,0);assert(item('m_adc_enabled')~=0)
   write(A,0);assert(item('m_adc_enabled')==0,'GPIO release did not reach ADC')
   write(A,mask);assert(item('m_adc_enabled')~=0)
   write(A+3,0);assert(item('m_adc_enabled')==0)
   write(G+3,4);write(G,4);write(G+1,0);assert(item('m_hardware_id_asserted')~=0)
   write(G,0);assert(item('m_hardware_id_asserted')==0)
   write(G,4);assert(item('m_hardware_id_asserted')~=0)
   write(G+3,0);assert(item('m_hardware_id_asserted')==0)
  end
  -- Unbound pins and original-only ports still traverse real mapped handlers.
  local ports={{0xfffff400,false},{0xfffff408,false},{0xfffff410,false},
               {0xfffff430,true}}
  if cpu.shortname=='mc68328' then
   table.insert(ports,{0xfffff438,false})
   table.insert(ports,{0xfffff440,true})
   table.insert(ports,{0xfffff448,true})
  else
   write(0xfffff000,read(0xfffff000)|1) -- EZ Port A uses SCR.WDTH8
  end
  for _,port in ipairs(ports) do
   local P=port[1]
   if P~=0xfffff400 or cpu.shortname=='mc68328' then write(P+3,0x80) end
   if port[2] then write(P+2,0) end
   write(P,0);write(P+1,0x80);assert((read(P+1)&0x80)==0)
   write(P,0x80);assert((read(P+1)&0x80)==0x80)
   write(P+1,0);assert((read(P+1)&0x80)==0)
  end
  if cpu.shortname=='mc68ez328' then
   local A,SCR=0xfffff400,0xfffff000
   write(A+1,0x80);assert((read(A+1)&0x80)==0x80)
   local control=read(SCR)
   write(SCR,control&0xfe);assert(read(A+1)==0,'SCR did not deselect Port A')
   write(SCR,control|1);assert((read(A+1)&0x80)==0x80,'SCR did not restore preloaded output')
  end
  print('PASS native GPIO '..cpu.shortname..': all mapped ports, direction, selection and board pin levels')
 end)
 if not ok then print('FAIL native GPIO '..tostring(err)) end
 machine:exit()
end)
