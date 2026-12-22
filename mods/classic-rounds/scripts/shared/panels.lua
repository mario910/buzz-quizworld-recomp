-- section classicScript

IncludeScript('PointsBuilderRoundPS3')
local play = startScript
local eliminated, step = {}, 0
local stakes={50,75,100,150}
-- Use the same native display as category selection. These rounds poll
-- controllers outside retail Judgement, so supply the remaining seconds.
local function startClock(limit)
  ShowCountdownTimer(limit,true)
  UpdateCountdownTimer(limit)
end
local function stopClock()
  StopCountdownTimer()
  HideCountdownTimer()
end
-- DoBuzzingFlipOff ignores its arguments and only animates tagged players.
-- Our panels belong to individual seats, including untagged players.
-- A clock confirms input without disclosing correctness before the reveal.
local function answerFace(i,correct)
  local a=AvatarInteraction
  a.Hide_AvatarFace(i,_UI_Panel2D_PosOrNeg)
  a.Hide_AvatarFace(i,_UI_Panel2D_PointDiff)
  if correct==nil then
    a.Show_AvatarFace(i,_UI_Panel2D_ReactionIcon)
  else
    a.Hide_AvatarFace(i,_UI_Panel2D_ReactionIcon)
    a.Update_AvatarFaceIcon(i,_UI_Panel2D_TickCross,correct and 'BZ3_GUI_Tick' or 'BZ3_GUI_Cross',0.5)
    a.Show_AvatarFace(i,_UI_Panel2D_TickCross)
    if correct then a.SetBackgroundTexture_ToCorrect(i)
    else a.SetBackgroundTexture_ToIncorrect(i) end
  end
end
local function resetFace(i)
  AvatarInteraction.Hide_AvatarFace(i,_UI_Panel2D_ReactionIcon)
  AvatarInteraction.Hide_AvatarFace(i,_UI_Panel2D_TickCross)
  AvatarInteraction.SetBackgroundTexture_ToNeutral(i)
end
local function closePanel(i)
  resetFace(i)
  scoreLight(i,0)
  AvatarInteraction.DoAnimation(i,_UI_ModelRef_ScorePanel,_UI_ScorePanel_Off)
  AvatarInteraction.Hide_AvatarFace(i,_UI_Panel2D_PosOrNeg)
  AvatarInteraction.Hide_AvatarFace(i,_UI_Panel2D_PointDiff)
  AvatarInteraction.Hide_AvatarBody(i,_UI_ModelRef_ScorePanel,_UI_ScorePanel_Model)
end
local function panelText(i,value)
  AvatarInteraction.Update_AvatarFaceText(i,_UI_Panel2D_PointDiff,tostring(value))
end
-- Reservoir sampling gives every buzzer on the same frame an equal chance.
local function sameFrame(previous,id,count)
  if count==1 or math.random(count)==1 then return id end
  return previous
end
