local f = assert(io.open('port/gameplay_api.h'))
assert(loadstring(assert(f:read('*a'):match('R"lua%((.-)%)lua"'))))()
f:close()
local api, calls, seen = BuzzGameplay, 0, 0
local function base(a,b,c)
    calls=calls+1
    assert(a==3 and b==nil and c==5)
    return 7,nil,9,nil
end
Test={fn=base}
api.extension('test','',{['before:Test.fn']=true,['after:Test.fn']=true,
    ['modifyArgs:Test.fn']=true,['modifyReturn:Test.fn']=true,['around:Test.fn']=true},function(Buzz)
    assert(Buzz.apiVersion==3)
    Buzz.hook.before('Test.fn',function() error('isolated') end)
    Buzz.hook.modifyArgs('Test.fn',function(ctx) return {ctx.args[1]+1,nil,5} end)
    Buzz.hook.around('Test.fn',function(ctx,original) original(); error('after call') end)
    Buzz.hook.modifyReturn('Test.fn',function(ctx) return {n=4,ctx.results[1]+1,nil,9} end)
    Buzz.hook.after('Test.fn',function(ctx) if ctx.results[1]==8 then seen=seen+1 end end)
end)
for i=1,3 do
    if i==3 then Test={fn=base} end
    api.install('support')
    assert(select('#',Test.fn(2))==4)
end
assert(calls==3 and seen==3)
api.extension('other','',{['replace:GetValue']=true},function(Buzz)
    Buzz.hook.replace('GetValue',function() return 23 end)
end)
function GetValue() return 1 end
api.install('support')
assert(GetValue()==23)
assert(not pcall(api.extension,'bad','',{},function(Buzz) Buzz.hook.before('Test.fn',base) end))
