local location,automaticPrompt
-- All coordinates are relative to the centre of a 1280 x 720 stage.
local sceneId='buzz.classic-expansion'
local function scene(op,...)
  return IncludeScript('@buzz-port/scene',sceneId,op,...)
end
local function travelAudio(event,arg)
  if mode~='Globetrotter' then return end
  local audio='buzz.globetrotter.audio'
  if event=='flight' then return IncludeScript('@buzz-port/audio',audio,'music',arg,sceneId) end
  if event=='stop' or event=='speaking' then return IncludeScript('@buzz-port/audio',audio,event) end
  return IncludeScript('@buzz-port/audio',audio,'speech',(locale or '')..'/'..event)
end
local function effect(name)
  IncludeScript('@buzz-port/audio',sceneId,'effect',name)
end

local pulseStart
local function drawWorld(t,from,to,options)
  if not to then return scene('hide') end
  if not scene('begin') then return false end
  local sin,cos,sqrt=math.sin,math.cos,math.sqrt
  local function ease(x)
    x=math.max(0,math.min(1,x))
    return x*x*(3-2*x)
  end
  local function dot(a,b) return a[1]*b[1]+a[2]*b[2]+a[3]*b[3] end
  local function cross(a,b)
    return {a[2]*b[3]-a[3]*b[2],a[3]*b[1]-a[1]*b[3],a[1]*b[2]-a[2]*b[1]}
  end
  local function unit(a)
    local n=sqrt(math.max(dot(a,a),0.000000000001))
    return {a[1]/n,a[2]/n,a[3]/n}
  end
  local function add(a,b,x,y)
    return {a[1]*x+b[1]*y,a[2]*x+b[2]*y,a[3]*x+b[3]*y}
  end
  local function point(name,fallback)
    if name then
      local id,x,y,z=scene('anchor',name)
      if id and id>0 then return id,{x,y,z} end
    end
    return 0,fallback
  end
  local flying,opening,picking=t>=0,not from,t==-2
  local progress=ease((t-0.35)/3.45)
  local expand=flying and ease(t/0.45)*(1-ease((t-(opening and 1.9 or 4.5))/0.6)) or 0
  local origin,a=point(from,{-0.93612,0.34202,0.08190})
  local dest,b=point(to,{0,0.20791,0.97815})
  local cosine=math.max(-1,math.min(1,dot(a,b)))
  local angle=math.acos(cosine)
  local tangent=unit(add(b,a,1,-cosine))
  local north={0,1,0}
  if dot(tangent,tangent)<0.9 then tangent=unit(cross(a,north)) end
  local function at(u) return add(a,tangent,cos(angle*u),sin(angle*u)) end
  local front=flying and at(opening and ease(t/1.9) or progress) or b
  local right=unit(cross(north,front))
  local up=cross(front,right)
  local light=add(add(front,right,0.6,-0.35),up,1,0.7)
  local height=math.max(0,sin(3.14159265*progress))
  local radius=151+expand*(79-26*height)
  local cx,cy=22,6+43*expand
  local function project(p) return cx+radius*dot(right,p),cy-radius*dot(up,p) end
  local function ring(r,color,alpha,w) scene('circle',cx,cy,r,color,alpha,w) end
  if expand>0 then scene('shade',-188,90,0x040926,175*expand) end
  for i=14,1,-1 do ring(radius+i*2,0x2bb6ff,(15-i)*3,3) end
  ring(radius+4,0x061b54,255,0)
  for i=60,1,-1 do ring(radius*i/60,0x083388+i*257,255,0) end
  local colors={0x2d85ff,0xff8314,0x45f049,0xffdd2a}
  if dest>0 then scene('tint',dest,0xffca2d) end
  local markers={}
  for i,name in ipairs(options or {}) do
    local id,pos=point(name)
    if id>0 and colors[i] then
      markers[i]=pos
      scene('tint',id,colors[i])
    end
  end
  scene('mesh',cx,cy,radius,right[1],right[2],right[3],up[1],up[2],up[3],
        front[1],front[2],front[3],light[1],light[2],light[3],53)
  ring(radius,0x99f8ff,255,2)
  ring(radius+5,0x2cbaff,200,2)
  local function beacon(p,color)
    if not p or dot(p,front)<0.03 then return end
    local x,y=project(p)
    pulseStart=pulseStart or GetTimeNow()
    local pulse=GetTimeDifferenceSecondsNow(pulseStart)%1
    scene('circle',x,y,8+16*pulse,0xffffff,218*(1-pulse),2)
    scene('circle',x,y,9,0x091847,255,0)
    scene('circle',x,y,7,0xffffff,255,0)
    scene('circle',x,y,5,color,255,0)
  end
  if picking then for i=1,4 do beacon(markers[i],colors[i]) end end
  if dest>0 and (not flying or opening or progress>0.87) then beacon(b,0xff8600) end
  if flying and expand>0.04 then
    scene('sprite',origin,cx-350,cy+76,expand*2.7)
    scene('sprite',dest,cx+350,cy+76,expand*3)
  elseif not flying and not picking then scene('sprite',dest,cx+152,cy+112,1.65) end

  -- Project a great-circle route, then bend the aircraft track above it.
  if flying and not opening then
    local normal=cross(a,tangent)
    local function pos(u)
      local x,y=project(at(u))
      local h=math.min(52,angle*62)*sin(3.14159265*u)
      return x+h*dot(normal,right),y-h*dot(normal,up)
    end
    for i=0,59 do
      local u=i/60
      if dot(at(u),front)>=0 then
        local x,y=pos(u)
        local xx,yy=pos(u+0.011)
        scene('line',x,y,xx,yy,u<progress and 0xffeb7b or 0xffffff,u<progress and 255 or 151,3)
      end
    end
    if t<3.9 then
      local x,y=pos(progress)
      local xx,yy=pos(progress+0.005)
      local dx,dy=xx-x,yy-y
      local k=(0.76+height*0.48)*(1-ease((t-3.55)/0.35))
      local scale=k/math.max(0.00001,sqrt(dx*dx+dy*dy))
      local function vertex(u,v) return x+scale*(dx*u-dy*v),y+scale*(dx*v+dy*u) end
      for side=-1,1,2 do
        local w=side*(32-8*height)
        local color=side>0 and 0x8cc1f8 or 0xffffff
        local ax,ay=vertex(13,0)
        local bx,by=vertex(-8,w)
        local mx,my=vertex(-14,w)
        local nx,ny=vertex(-4,0)
        scene('triangle',ax,ay,bx,by,mx,my,color,255)
        scene('triangle',ax,ay,mx,my,nx,ny,color,255)
        ax,ay=vertex(-12,0)
        bx,by=vertex(-26,side*13)
        mx,my=vertex(-24,0)
        scene('triangle',ax,ay,bx,by,mx,my,0xffba19,255)
      end
      local ax,ay=vertex(-22,0)
      local bx,by=vertex(23,0)
      scene('line',ax,ay,bx,by,0x0f3575,255,k*13)
      scene('line',ax,ay,bx,by,0xffffff,255,k*10)
      ax,ay=vertex(18,0)
      scene('circle',ax,ay,k*4,0x1c5ca8,255,0)
    end
  end
  return scene('show')
end

local function globe(seconds,from,to,options)
  if mode~='Globetrotter' then return false end
  local ok,shown=pcall(drawWorld,seconds,from,to,options)
  if ok then return shown end
  scene('hide')
  IncludeScript('@buzz/log/'..string.sub(tostring(shown),1,100))
  return false
end
local function travel(place,automatic)
  local from=location
  location=place
  if from==place or not globe(0,from,place) then return end
  local tab=QuestionTabSupport
  tab.PrepareQuestionTabWithTextString(from and (from..'   >   '..place) or place)
  tab.PresentQuestionTabWithNamedText()
  tab.ForceShowContentsOfQuestionTab()
  local start=GetTimeNow()
  local ids=roster()
  local buzz=edges(ids,0,0)
  if from then
    effect('takeoff')
    travelAudio('flight',place)
    if automatic and not travelAudio(automatic) then react('next') end
    BuzzerSounds.SetToAllButtons()
  end
  local arrived=false
  local duration=from and 5.2 or 2.5
  repeat
    coroutine.yield()
    local elapsed=GetTimeDifferenceSecondsNow(start)
    local skip=false
    if from then
      for _,id in ipairs(ids) do if buzz(id,0) and elapsed>0.5 then skip=true end end
    end
    if skip then break end
    -- Hold the landing for a long automatic announcement, with a bound
    -- in case the audio device stops processing buffers.
    if from and elapsed>=3.8 and not arrived then effect("arrival");arrived=true end
    if elapsed>=duration and (not automatic or elapsed>=11 or not travelAudio('speaking')) then break end
    if not globe(math.min(duration,elapsed),from,place) then break end
  until false
  if from then
    BuzzerSounds.SetToNoButtons()
    travelAudio('stop')
  end
  globe(-1,nil,place)
  tab.WithdrawQuestion(0.35)
  WaitSeconds(0.35)
end
