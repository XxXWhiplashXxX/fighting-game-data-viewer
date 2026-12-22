-- random two-player versus, logging attack rows and sounds against each record's animation frame
math.randomseed(tonumber(os.getenv("FV_SEED") or "1"))
local f=0
local cpu=manager.machine.devices[":maincpu"]
local sp=cpu.spaces["program"]
local out=io.open(os.getenv("FV_LOG") or "/tmp/pt/log.txt","w")
local RB=tonumber(os.getenv("FV_RECS") or "ff3000",16); local NR=tonumber(os.getenv("FV_NREC") or "4")
local IDO=tonumber(os.getenv("FV_IDO") or "52",16); local ROWO=tonumber(os.getenv("FV_ROWO") or "80",16); local QB=tonumber(os.getenv("FV_Q") or "ff27d8",16)
local RECS={}; for i=0,NR-1 do RECS[#RECS+1]=RB+0x400*i end
local rowhit={}
local snd={}
local function rec_of(a6) for _,b in ipairs(RECS) do if a6==b then return b end end return nil end
TAP1=sp:install_write_tap(RB,RB+0x400*NR-1,"rows",function(off,data,mask)
  local b=off & 0xfffc00; local o=off-b
  if o==ROWO then rowhit[b]=true end
end)
TAP2=sp:install_write_tap(QB,QB+0x3ff,"snd",function(off,data,mask)
  local a6=cpu.state["A6"].value & 0xffffff; local d1=cpu.state["D1"].value
  snd[#snd+1]={a6,d1 & 0xffff}
end)
local btn={ {":IN0","P1 Button 1"},{":IN0","P1 Button 2"},{":IN0","P1 Button 3"},{":IN1","P1 Button 4"},{":IN1","P1 Button 5"},{":IN1","P1 Button 6"},
            {":IN0","P2 Button 1"},{":IN0","P2 Button 2"},{":IN0","P2 Button 3"},{":IN1","P2 Button 4"},{":IN1","P2 Button 5"},{":IN1","P2 Button 6"}}
local dirs={"Up","Down","Left","Right"}
local fields={}
for _,pn in ipairs({":IN0",":IN1",":IN2"}) do local p=manager.machine.ioport.ports[pn]; if p then for n,fl in pairs(p.fields) do fields[n]=fl end end end
local function set(n,v) if fields[n] then fields[n]:set_value(v) end end
-- motion inputs: list of direction sets per step (forward = Right for P1 on left; we just try both sides)
local motions={ {{"Down"},{"Down","Right"},{"Right"}}, {{"Down"},{"Down","Left"},{"Left"}}, {{"Right"},{"Down"},{"Down","Right"}}, {{"Left"},{"Down"},{"Down","Left"}},
  {{"Left"},{"Down","Left"},{"Down"},{"Down","Right"},{"Right"}}, {{"Right"},{"Down","Right"},{"Down"},{"Down","Left"},{"Left"}}, {{"Down"},{"Down"}}, {{"Down"},{},{"Down"}} }
local plan={{},{}}
local function newplan(p)
  local q={}
  local r=math.random()
  local hold={}
  if r<0.45 then local m=motions[math.random(#motions)]; for _,s in ipairs(m) do q[#q+1]={dirs=s,b={}}; q[#q+1]={dirs=s,b={}} end
  elseif r<0.6 then local d=({"Left","Right","Down"})[math.random(3)]; for i=1,50 do q[#q+1]={dirs={d},b={}} end; q[#q+1]={dirs={({"Right","Left","Up"})[math.random(3)]},b={}}
  else local nd=math.random(0,2); local ds={}; if nd>=1 then ds[1]=dirs[math.random(4)] end; if nd==2 then ds[2]=({"Left","Right"})[math.random(2)] end
       for i=1,math.random(3,15) do q[#q+1]={dirs=ds,b={}} end end
  local nb=(math.random()<0.15) and 2 or 1
  local bs={}; for i=1,nb do bs[#bs+1]=math.random(6) end
  if math.random()<0.1 then bs={1,2,3} end
  if math.random()<0.1 then bs={4,5,6} end
  local last=q[#q] or {dirs={},b={}}
  q[#q+1]={dirs=last.dirs,b=bs}; q[#q+1]={dirs=last.dirs,b=bs}
  for i=1,math.random(2,12) do q[#q+1]={dirs={},b={}} end
  plan[p]=q
end
emu.register_frame_done(function()
  f=f+1
  for n,_ in pairs(fields) do if n:match("^P%d ") then set(n,0) end end
  set("Coin 1",0); set("1 Player Start",0); set("2 Players Start",0)
  if f%600<4 and f>900 then set("Coin 1",1) end
  if f%600>=20 and f%600<24 and f>900 then set("1 Player Start",1) end
  if f%600>=40 and f%600<44 and f>900 then set("2 Players Start",1) end
  if f>1000 then
    for p=1,2 do
      if #plan[p]==0 then newplan(p) end
      local s=table.remove(plan[p],1)
      for _,d in ipairs(s.dirs) do set("P"..p.." "..d,1) end
      for _,b in ipairs(s.b) do set("P"..p.." Button "..b,1) end
    end
  end
  -- log
  local ev={}
  for _,b in ipairs(RECS) do
    local id=sp:read_u16(b+IDO)
    local g=sp:read_u8(b+0x60); local n=sp:read_u8(b+0x61); local fp=sp:read_u32(b+0x34)
    if rowhit[b] then ev[#ev+1]=string.format("R %x %d %d %d %x %d",b,id,g,n,fp,sp:read_u8(b+ROWO)) end
  end
  for _,e in ipairs(snd) do
    local b=rec_of(e[1])
    if b then ev[#ev+1]=string.format("S %x %d %d %d %x %x",b,sp:read_u16(b+IDO),sp:read_u8(b+0x60),sp:read_u8(b+0x61),sp:read_u32(b+0x34),e[2])
    else ev[#ev+1]=string.format("S %x - - - - %x",e[1],e[2]) end
  end
  if #ev>0 then out:write(f," ",table.concat(ev," | "),"\n") end
  rowhit={}; snd={}
  if f%3000==0 then out:flush() end
  if f%20000==0 then manager.machine.video:snapshot() end
  if f>=tonumber(os.getenv("FV_FRAMES") or "20000") then out:close(); manager.machine:exit() end
end)
