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

-- Resolve by owner and key, even if an alias later becomes a separate table.
local hits = 0
function Score() return 7 end
A = { score = Score }
B = A
local function observe(id, path)
    api.extension(id,'',{['before:'..path]=true},function(Buzz)
        Buzz.hook.before(path,function() hits=hits+1 end)
    end)
end
observe('plain','Score')
observe('global','_G.Score')
observe('tablea','A.score')
observe('tableb','B.score')
for i=1,5 do
    api.install('support')
    hits=0
    assert(Score()==7 and hits==2)
    assert(A.score()==7 and hits==4)
end
B = {score=function() return 8 end}
api.install('support')
hits=0
assert(B.score()==8 and hits==1 and A.score()==7 and hits==2)
for i,path in ipairs({'Score','_G.Score'}) do
    api.extension('rep'..i,'',{['replace:'..path]=true},function(Buzz)
        Buzz.hook.replace(path,function() return 99 end)
    end)
end
api.install('support')
assert(Score()==7)
observe('system','unpack')
observe('count','select')
api.install('support')
hits=0
assert(unpack({42})==42 and hits==1)
assert(select('#',1,2)==2 and hits==2)
assert(Score()==7 and hits==4)

-- API 4 publishes all claims together, even across several includes.
local function declarations() return {['round.support']=true,['pie.scoring']=true} end
local function bad(Buzz)
    Buzz.on('round.support', function() error('partial registration') end)
end
assert(not pcall(api.extension,'partial',declarations(),{},bad))
assert(not pcall(api.extension,'missing',{}, {},bad))
local seen4 = 0
api.extension('multi',declarations(),{},function(Buzz)
    assert(Buzz.apiVersion==4)
    Buzz.on('round.support',function() seen4=seen4+1 end)
    Buzz.on('pie.scoring',function() return 100 end)
end)
local ran=false
assert(not pcall(api.extension,'collision',declarations(),{},function() ran=true end))
assert(not ran)
api.install('support')
assert(seen4==1)
