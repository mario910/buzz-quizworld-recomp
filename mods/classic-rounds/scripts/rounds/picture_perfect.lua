local function presentCurrentQuestion(speech)
  -- Use the named-tab presentation (no teletype). A cached silent
  -- speech handle can return immediately, before the tab slides in.
  local voice=QuestionTabSupport.PresentQuestion(speech,false,nil,nil)
  WaitSeconds(0.35)
  if voice then Wait.ForSpeechToFinish(voice) end
  QuestionTabSupport.ForceShowContentsOfQuestionTab()
end
local function tileTurn(base)
  local ids=roster()
  local scores,locked={},{}
  local key=GetCorrectAnswerIndex()
  local winner
  local pictureVisible,firstPicture=false,true
  local function showPicture()
    if pictureVisible then return end
    if firstPicture then
      QuestionTabSupport.PrepareQuestion()
      AnswerBarSupport.PrepareAnswers()
      presentCurrentQuestion(LoadQuestionSpeech())
      AnswerBarSupport.PresentAnswers(0.35)
      firstPicture=false
    else
      presentCard()
    end
    pictureVisible=true
  end
  local function guess(stage)
    showPicture()
    if stage==3 or stage==7 then react('tiles') end
    local pressed=edges(ids,0,4)
    BuzzerSounds.SetToAllButtons()
    local window=stage==12 and 6 or 4
    startClock(window)
    local since=GetTimeNow()
    local player
    local eligible={}
    for _,i in ipairs(ids) do
      if not locked[i] and not HasContestantLeftGame(i) then
        eligible[i]=true
        UI_AvatarInterface.DoBuzzingFlipOn(i,500,'BUZZ!')
      end
    end
    while not player and GetTimeDifferenceSecondsNow(since)<window do
      UpdateCountdownTimer(window-GetTimeDifferenceSecondsNow(since))
      coroutine.yield()
      local tied=0
      for _,i in ipairs(ids) do
        if not locked[i] and not HasContestantLeftGame(i) and pressed(i,0) then
          tied=tied+1
          player=sameFrame(player,i,tied)
        end
      end
    end
    for i in pairs(eligible) do closePanel(i) end
    if not player then stopClock();return end
    -- HideCountdownTimer schedules removal after its exit animation.
    -- Reset in place when BUZZ immediately opens the answer window.
    CounterDisplaySetHighValue(5)
    UI_AvatarInterface.DoBuzzingFlipOn(player,500,'+')
    since=GetTimeNow()
    local b
    while not b and GetTimeDifferenceSecondsNow(since)<5 do
      UpdateCountdownTimer(5-GetTimeDifferenceSecondsNow(since))
      coroutine.yield()
      for j=1,4 do if pressed(player,j) then b=j;break end end
    end
    stopClock()
    closePanel(player)
    if b==key then winner=player;scores[player]=(scores[player] or 0)+500
    else
      locked[player]=true
      UI_AvatarInterface.DoBuzzingFlipOn(player,0,'')
      answerFace(player,false)
      WaitSeconds(0.7)
      closePanel(player)
    end
  end
  local stage=0
  for attempt=1,12 do
    loadDeck()
    if #deck==0 then break end
    if pictureVisible then withdrawCard(4);pictureVisible=false end
    local fast,answers,right=playCard(table.remove(deck),ids,nil,8)
    for _,i in ipairs(ids) do scores[i]=(scores[i] or 0)+(answers[i]==right and 200 or 0) end
    if fast then
      stage=stage+1
      frameAt(base,stage)
      WaitSeconds(0.25)
      guess(stage)
      local available=false
      for _,i in ipairs(ids) do
        if not locked[i] and not HasContestantLeftGame(i) then available=true end
      end
      if winner or stage==12 or not available then break end
    end
  end
  frameAt(base,12)
  if not winner and stage<12 then
    for _,i in ipairs(ids) do
      if not locked[i] and not HasContestantLeftGame(i) then guess(12);break end
    end
  end
  showPicture()
  react(winner and 'solved' or 'miss')
  AnswerBarSupport.CustomHighlightBarXofY(key,4)
  settle(scores)
end
