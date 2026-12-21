-- Lua 5.1 guest API tests, no disc or platform UI required.
local function source(path)
    local f=assert(io.open(path,'rb'))
    local s=f:read('*a')
    f:close()
    return s
end
local loadApi=assert(loadstring(assert(source('port/frontend_api.h'):match('R"lua%((.-)%)lua"'))))
local settings, state, choices, trace = {}, {}, {}, {}
function IncludeScript(msg,id,key,action,value)
    if msg=='@buzz-port/mod' then return settings[key] end
    if msg=='@buzz-port/state' then
        if action=='choice' then choices[value]=true; return true end
        if action=='is' then return state[key]==value end
        if action=='save' then state[key]=value; return true end
    end
    trace[#trace+1]=msg
end
local function start()
    BuzzFrontend=nil
    loadApi()
end
local function mod(name)
    local fn=assert(loadstring('return function(Buzz)\n'..source('examples/mods/'..name..'/scripts/init.lua')..'\nend'))()
    BuzzFrontend.register(name,fn)
end
start()
local events={}
DoFlagSelectScreen=function() end
BuzzerInstructionSequence={}
BuzzFrontend.register('bad',function(B)
    B.on('frontend.boot',function() error('isolated') end)
end)
BuzzFrontend.register('ok',function(B)
    for _,event in ipairs({'boot','settings','menu','locale','buzzers','save'}) do
        B.on('frontend.'..event,function() events[event]=(events[event] or 0)+1 end)
    end
    B.on('frontend.settings',function() assert(B.save('lang','pl')) end)
end)
BuzzFrontend.run(false)
loadApi()
BuzzFrontend.register('ok',function() error('duplicate') end)
BuzzFrontend.run(true)
assert(events.boot==1 and events.menu==1 and events.settings==1 and events.locale==1)
assert(events.buzzers==1 and events.save==1 and state.lang=='pl')

start()
local connected,two,shown,warnings,checks=true,true,0,0,0
function AreAnyBuzzersConnected() return connected end
function TwoSetsOfDevicesArePluggedIn() return two end
function EnableTRCBuzzerCheckerWithPausing(on) assert(on);checks=checks+1 end
function DisablePSButtonToPause() end
local seq={
    Begin=function() BuzzerInstructionSequence.HasStarted=true; shown=shown+1 end,
    DoEightPlayerWarningScreen=function() warnings=warnings+1 end
}
seq.End=function() if two then seq.DoEightPlayerWarningScreen() end end
BuzzerInstructionSequence=seq
mod('skip-buzzer-instructions')
BuzzFrontend.run(false)
BuzzFrontend.run(false)
local function session()
    seq.Begin()
    seq.End()
end
-- A second receiver can appear while the basic screen is skipped.
settings={basic=true,warning=false,first=false}
two=false
seq.Begin()
two=true
seq.End()
assert(shown==1 and warnings==1 and checks==0)

-- The 8P warning was never displayed if the second receiver left.
settings={basic=true,warning=true,first=true}
seq.Begin()
two=false
seq.End()
assert(not state.two and not state.one)
two=true
session()
assert(warnings==2 and state.two=='seen')
-- Even with skipping enabled, a new configuration gets its first warning.
state={one='seen'}
two=false
seq.Begin()
two=true
seq.End()
assert(warnings==3 and not state.two)
state={}
shown,warnings,checks=0,0,0
session()
session()
assert(shown==1 and warnings==1 and checks==1)
two=false
session()
session()
assert(shown==2 and checks==2)
two=true
session()
assert(checks==3)
connected=false
session()
assert(shown==3 and warnings==2)
connected=true
seq.Begin()
connected=false
seq.End()
assert(shown==4 and warnings==3)
connected=true
settings.basic=false
session()
assert(shown==5 and warnings==3)

local prompts=0
local function launch(codes,selection)
    start()
    BuzzerInstructionSequence=nil
    function DoFlagSelectScreen(options,index)
        prompts=prompts+1
        coroutine.yield('shown')
        return selection or index
    end
    mod('remember-language')
    BuzzFrontend.run(false)
    BuzzFrontend.run(false)
    local options={}
    for i,code in ipairs(codes) do options[i]={'label',code} end
    local co=coroutine.create(function() return DoFlagSelectScreen(options,1) end)
    local ok,result=coroutine.resume(co)
    assert(ok,result)
    if result=='shown' then ok,result=coroutine.resume(co) end
    assert(ok,result)
    return codes[result]
end
settings={}
state={}
assert(launch({'ENG','POL'},2)=='POL' and prompts==1)
assert(launch({'POL','ENG'})=='POL' and prompts==1)
assert(choices.POL and choices.ENG)
state.locale='ENG' -- desktop selection
assert(launch({'POL','ENG'})=='ENG' and prompts==1)
settings.ask=true
assert(launch({'ENG','POL'},2)=='POL' and prompts==2)
settings.ask=false
assert(launch({'ENG','CZE'},2)=='CZE' and prompts==3)
assert(launch({'CZE','ENG'})=='CZE' and prompts==3)

start()
local calls=0
local function boot() calls=calls+1 end
assert(not pcall(BuzzFrontend.register,'wrong',function(B)
    B.on('frontend.boot',boot)
end,{['frontend.menu']=true}))
BuzzFrontend.register('four',function(B)
    assert(B.apiVersion==4)
    B.on('frontend.boot',boot)
    B.on('frontend.menu',boot)
end,{['frontend.boot']=true,['frontend.menu']=true})
BuzzFrontend.run(true)
assert(calls==2)
