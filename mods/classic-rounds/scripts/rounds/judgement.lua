local function judge(mode)
  local rank = mode == 'TopRank'
  local compare = mode == 'HigherLower'
  local note = mode == 'FactOrFiction' and solutions[Text.DEBUGGetQuestionText()] or ''
  local key = {IsAnswerCorrect(1) and 1 or 2}
  if rank then
    for i=1,4 do key[i] = GetShuffledAnswerIndex(i) end
  end
  local players = collect(rank,rank and 30 or 15,compare)
  BuzzerSounds.SetToNoButtons()
  local fastest, survivors, active, best = 31, 0, 0, 0
  for i,p in pairs(players) do
    if rank and #p.order>0 then closePanel(i) end
    p.hits = 0
    for j,b in ipairs(p.order) do
      if b == key[j] then p.hits = p.hits + 1 end
    end
    active=active+1
    best=math.max(best,p.hits)
    if not rank and #p.order>0 then answerFace(i,p.hits==1) end
    if p.hits == #key then
      fastest = math.min(fastest,p.time)
      survivors = survivors + 1
    elseif compare then eliminated[i] = true end
  end
  if rank then
    for i,p in pairs(players) do
      UI_AvatarInterface.DoBuzzingFlipOn(i,0,'')
      panelText(i,p.hits..'/4')
    end
    WaitSeconds(1.45)
  else
    WaitSeconds(1)
  end
  if compare then step = step + 1 end
  for i,p in pairs(players) do
    local points = 0
    if rank then
      points = 50*p.hits
      if p.hits == 4 and p.time == fastest then points = points + 50 end
    elseif p.hits == 1 then
      points = compare and stakes[step] or 100
    end
    SetContestantIterationScore(i,points)
    if not rank then resetFace(i) end
    UI_AvatarInterface.DoBuzzingFlipOn(i,points,'+')
    scoreLight(i,rank and p.hits~=4 and 0 or points)
    if compare and eliminated[i] then
      answerFace(i,false)
    end
  end
  if compare and survivors==1 and next(eliminated) and step<4 then
    react('last')
  elseif rank then
    react(best==4 and 'perfect' or best==3 and 'close' or 'order')
  elseif survivors==0 then
    react('miss')
  else
    react(survivors==active and 'perfect' or 'good')
  end
  local reset=survivors==0 or step==4 or IsLastRoundIteration()
  if rank then
    local answers = {}
    for position,button in ipairs(key) do
      answers[position] = position..'.  '..Text.DEBUGGetAnswerText(button)
    end
    AnswerBarSupport.WithdrawCustomAnswers(0.25,4)
    WaitSeconds(0.3)
    AnswerBarSupport.PrepareAnswerBarsWithTextString(answers)
    AnswerBarSupport.PresentCustomAnswers(0.2,4)
  else
    AnswerBarSupport.CustomHighlightBarXofY(key[1],2)
    if note and note~='' then
      -- Replace the statement after the reveal. Text on the animated
      -- studio background was hard to read against bright camera shots.
      WaitSeconds(1)
      QuestionTabSupport.WithdrawQuestion(0.35)
      WaitSeconds(0.4)
      QuestionTabSupport.PrepareQuestionTabWithTextString(note)
      QuestionTabSupport.PresentQuestionTabWithNamedText()
      WaitSeconds(0.3)
      QuestionTabSupport.ForceShowContentsOfQuestionTab()
    end
  end
  WaitSeconds(note and note~='' and 5 or 3)
  for i in pairs(players) do
    closePanel(i)
    if compare and not reset and eliminated[i] then
      AvatarInteraction.SetBackgroundTexture_ToIncorrect(i)
    end
  end
  if compare and reset then
    for i in pairs(eliminated) do
      if not HasContestantLeftGame(i) then resetFace(i) end
    end
    eliminated,step={},0
  end
  WaitSeconds(0.35)
  UI_AvatarInterface.SynchronizeAllScores()
  UI_AvatarInterface.UpdateRankings()
end
