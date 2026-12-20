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
