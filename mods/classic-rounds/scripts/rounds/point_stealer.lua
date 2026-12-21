local chooseRival
local function stealPoints(thief)
  if not thief then react('miss');return end
  if not PointStealer then IncludeScript('QuizSupportCode_PointStealer') end
  SetActiveContestantIndex(thief)
  DisableTauntingForAllContestants()
  local before = GetContestantTotalPointsForGame(thief)
  local target
  if GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()>2 then react('rival') end
  local wide=GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()>4
  if wide then
    -- The retail steal judgement addresses only four floor lights.
    local prompt=Names.GetContestantSpecificText(thief,'BuzzPS3PointStealChooseSteal')
    target=chooseRival(thief,prompt)
  else
    -- Native judgement transfers the points. Use QW's choice UI but not
    -- its full Mix-round results choreography on the Quiz TV scene.
    PointStealer.DoPointStealingInterfaceFlashFloorLightInSeatOrder(thief)
    PointStealer.DisplayQuestionBarWithPointStealingText(thief)
    -- QW binds the four buttons to seats, including any empty slots.
    local seats={'-','-','-','-'}
    for i=1,GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
      local seat=GetContestantSeatIndex(i)
      if i~=thief and not HasContestantLeftGame(i) and seat>=1 and seat<=4 then
        seats[seat]=GetContestantName(i)
      end
    end
    AnswerBarSupport.PrepareAnswerBarsWithTextString(seats)
    AnswerBarSupport.PresentCustomAnswers(0.2,4)
    PointStealer.RunPointStealingJudgement(GetContestantSeatIndex(thief), nil)
    target = GetActiveContestantIndex()
    AnswerBarSupport.WithdrawCustomAnswers(0.25,4)
    PointStealer.HideQuestionBarWithPointStealingText()
  end
  -- The picture buzzer bypasses Mix's answer judgement. In that case
  -- selecting a victim changes the active player but awards no points.
  if target and target > 0 and target ~= thief and not HasContestantLeftGame(target) then
    if GetContestantTotalPointsForGame(thief) == before and
       GetContestantIterationScore(thief) == 0 and GetContestantIterationScore(target) == 0 then
      local amount = math.min(300, GetContestantTotalPointsForGame(target))
      if amount > 0 then
        SetContestantIterationScore(target,-amount)
        SetContestantIterationScore(thief,amount)
      end
    end
    local gain=GetContestantIterationScore(thief)
    if gain>0 then
      react('steal')
      if wide then
        -- The Mix transfer choreography references 4P-only models.
        UI_AvatarInterface.DoBuzzingFlipOn(target,gain,'-')
        UI_AvatarInterface.DoBuzzingFlipOn(thief,gain,'+')
        scoreLight(target,-gain)
        scoreLight(thief,gain)
        WaitSeconds(2)
        closePanel(target)
        closePanel(thief)
        WaitSeconds(0.35)
      else
        UI_AvatarInterface.DoStealingSequence(thief,target)
      end
    end
  end
  UI_AvatarInterface.SynchronizeAllScores()
  UI_AvatarInterface.UpdateRankings()
  for i=1,GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
    if not wide and i ~= thief then PointStealer.turnOffSpecificRiserFloor(i) end
  end
  EnableTauntingForAllContestants()
end
