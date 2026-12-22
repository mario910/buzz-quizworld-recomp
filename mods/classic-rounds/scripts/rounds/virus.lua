local function frameAt(base,n)
  Video.SetNextFrame(0,base+n)
  Wait.ForVideoFrameToBeShown(base+n)
end
-- Use native answer bars at both levels. Five to seven opponents fit
-- into at most four pairs. Keep contestant IDs separate from seat/rank.
chooseRival=function(giver,header)
  local targets={}
  for _,id in ipairs(roster()) do
    if id~=giver then table.insert(targets,id) end
  end
  if #targets>4 then
    local groups={}
    for i=1,#targets,2 do
      local name=GetContestantName(targets[i])
      if targets[i+1] then name=name..' / '..GetContestantName(targets[i+1]) end
      table.insert(groups,name)
    end
    local first=choose(giver,groups,header)*2-1
    targets={targets[first],targets[first+1]}
  end
  if HasContestantLeftGame(giver) then return end
  local names,active={},{}
  for _,id in ipairs(targets) do
    if not HasContestantLeftGame(id) then
      table.insert(names,GetContestantName(id))
      table.insert(active,id)
    end
  end
  local id=active[#active>1 and choose(giver,names,header) or 1]
  if id and not HasContestantLeftGame(id) and not HasContestantLeftGame(giver) then return id end
end
local function chooseVirusTarget()
  local ids=roster()
  local giver=pilot or ids[1]
  if not giver or HasContestantLeftGame(giver) then giver=ids[1] end
  if not giver then return end
  react(#ids>2 and 'rival' or 'virus')
  local prompts={
    cs='Komu předáš virus?',da='Hvem vil du smitte?',de='Wen willst du anstecken?',
    el='Σε ποιον θα μεταδώσεις τον ιό;',es='¿A quién le pasas el virus?',
    fi='Kenelle tartutat viruksen?',fr='À qui passes-tu le virus ?',
    hr='Kome želiš prenijeti virus?',hu='Kinek adod át a vírust?',
    it='A chi passi il virus?',ja='ウイルスを渡す相手を選んでください',ko='바이러스를 전할 상대를 선택하세요',
    nl='Aan wie geef je het virus door?',no='Hvem vil du smitte?',
    pl='Wybierz, komu przekazujesz wirusa.',pt='Quem vai receber o vírus?',
    ru='Кому передашь вирус?',sv='Vem vill du smitta?',tr='Virüsü kime bulaştıracaksın?',
    uk='Кому передаси вірус?',zh='请选择要把病毒传给的对手'
  }
  local prompt=prompts[string.sub(locale or '',1,2)] or 'Choose who gets the virus.'
  local id=chooseRival(giver,GetContestantName(giver)..' - '..prompt) or giver
  if #ids==2 then
    -- No decision to make with just one opponent. Show the handover instead.
    local tab=QuestionTabSupport
    tab.PrepareQuestionTabWithTextString(titleText..'   '..GetContestantName(giver)..' > '..GetContestantName(id))
    tab.PresentQuestionTabWithNamedText()
    tab.ForceShowContentsOfQuestionTab()
    WaitSeconds(1.8)
    tab.WithdrawQuestion(0.35)
    WaitSeconds(0.4)
  end
  pilot=id
  return id
end
local function virusTurn(base,id)
  if not id then return end
  local pressed=edges({id},1,4)
  local key=GetCorrectAnswerIndex()
  startClock(12)
  local start,stage,loss,solved=GetTimeNow(),-1,0,false
  UI_AvatarInterface.DoBuzzingFlipOn(id,0,'-')
  BuzzerSounds.SetToAnswerButtonsOnly()
  local tried,wrongUntil={},nil
  scoreLight(id,0)
  markStake(id)
  local function showLoss()
    panelText(id,stage*20+loss)
    local tint=AvatarInteraction.SetTextTransitionColourMorph
    if tint and stage*20+loss>0 then tint(id,_UI_Panel2D_PointDiff,'Red','White',0.8) end
  end
  while not solved and GetTimeDifferenceSecondsNow(start)<12 do
    local elapsed=GetTimeDifferenceSecondsNow(start)
    UpdateCountdownTimer(12-elapsed)
    if wrongUntil and elapsed>=wrongUntil then
      wrongUntil=nil
      resetFace(id)
      AvatarInteraction.Show_AvatarFace(id,_UI_Panel2D_PosOrNeg)
      AvatarInteraction.Show_AvatarFace(id,_UI_Panel2D_PointDiff)
      showLoss()
    end
    elapsed=math.floor(elapsed)
    if stage~=elapsed then
      stage=elapsed
      -- Keep polling buzzers while the next frame is decoded.
      Video.SetNextFrame(0,base+math.min(11,stage))
      showLoss()
    end
    coroutine.yield()
    for b=1,4 do
      if not tried[b] and pressed(id,b) then
        tried[b]=true
        if b==key then solved=true; break end
        loss=loss+75
        wrongUntil=GetTimeDifferenceSecondsNow(start)+0.55
        answerFace(id,false)
        showLoss()
      end
    end
  end
  -- Freeze the penalty before the video wall decodes the final frame.
  local seconds=math.min(12,math.floor(GetTimeDifferenceSecondsNow(start)))
  local points=(solved and 200 or 0)-seconds*20-loss
  stopClock()
  -- A quick retry must not erase the previous miss in the same frame.
  -- Scoring is already frozen, so this never changes the time penalty.
  if solved and wrongUntil then
    local left=wrongUntil-GetTimeDifferenceSecondsNow(start)
    if left>0 then WaitSeconds(left) end
  end
  if solved and points<=0 then
    -- Correct eventually, but the accumulated penalties consumed the award.
    resetFace(id)
    AvatarInteraction.Hide_AvatarFace(id,_UI_Panel2D_PosOrNeg)
    AvatarInteraction.Hide_AvatarFace(id,_UI_Panel2D_PointDiff)
    AvatarInteraction.Update_AvatarFaceIcon(id,_UI_Panel2D_TickCross,'BZ3_GUI_TickSlow',0.5)
    AvatarInteraction.Show_AvatarFace(id,_UI_Panel2D_TickCross)
  else
    answerFace(id,solved)
  end
  frameAt(base,12)
  react(solved and 'cured' or 'miss')
  AnswerBarSupport.CustomHighlightBarXofY(key,4)
  WaitSeconds(1)
  closePanel(id)
  settle({[id]=math.max(-GetContestantTotalPointsForGame(id),points)})
end
