#pragma once
constexpr char frontend_api[] = R"lua(
if BuzzFrontend then return end
local bridge, loaded, listeners = IncludeScript, {}, {}
local allowed = {['frontend.boot']=true,['frontend.locale']=true,['frontend.buzzers']=true,
                 ['frontend.home']=true,['frontend.menu']=true,['frontend.settings']=true,['frontend.save']=true}
local function log(id, message)
    bridge('@buzz/log/'..id..'/'..tostring(message))
end
local function fire(event, ctx, owner)
    for _,h in ipairs(listeners[event] or {}) do
        if not owner or h.id==owner then
            local ok, err=pcall(h.fn,ctx)
            if not ok then log(h.id,'error/'..event..'/'..tostring(err)) end
        end
    end
end
BuzzFrontend = {}
function BuzzFrontend.register(id, entry, events)
    if loaded[id] then return end
    loaded[id]=true
    local staged, saving={},false
    local B={id=id,apiVersion=events and 4 or 3}
    function B.on(event, fn)
        assert(allowed[event] and type(fn)=='function','Invalid frontend handler')
        if events then
            assert(events[event], 'Undeclared or duplicate frontend event')
            events[event] = nil
        end
        staged[#staged+1]={id=id,event=event,fn=fn}
    end
    function B.setting(key) return bridge('@buzz-port/mod',id,key) end
    function B.log(message) log(id,message) end
    function B.matches(key,value) return bridge('@buzz-port/state',id,key,'is',value) end
    function B.choice(key,value) return bridge('@buzz-port/state',id,key,'choice',value) end
    function B.save(key,value)
        if saving or not bridge('@buzz-port/state',id,key,'save',value) then return false end
        saving=true
        fire('frontend.save',{key=key,value=value},id)
        saving=false
        return true
    end
    entry(B)
    assert(not events or not next(events), "Missing declared frontend event")
    for _,h in ipairs(staged) do
        listeners[h.event]=listeners[h.event] or {}
        table.insert(listeners[h.event],h)
    end
end
function BuzzFrontend.home()
    if Menu and Menu.Home then fire('frontend.home',Menu.Home) end
end
local booted=false
function BuzzFrontend.run(menu)
    if not booted then booted=true; fire('frontend.boot') end
    if menu then
        fire('frontend.menu',Menu)
        fire('frontend.settings',Menu)
    else
        if type(DoFlagSelectScreen)=='function' then fire('frontend.locale') end
        if type(BuzzerInstructionSequence)=='table' then
            fire('frontend.buzzers',BuzzerInstructionSequence)
        end
    end
end
)lua";
