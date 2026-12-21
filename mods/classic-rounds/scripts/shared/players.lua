-- Choice and reveal rounds share edge-triggered input. Only the active
-- contestant can spend a turn. In open play the first correct edge wins.
local pilot, pot, seats, deck, sourceDeck = nil, 0, {}, {}, {}
local function roster()
  local ids = {}
  for i=1,GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
    if not HasContestantLeftGame(i) then table.insert(ids,i) end
  end
  return ids
end
local function nextSeat()
  if #seats == 0 then
    seats = roster()
    table.sort(seats,function(a,b)
      local x,y=GetContestantTotalPointsForGame(a),GetContestantTotalPointsForGame(b)
      return x<y or (x==y and a<b)
    end)
  end
  while #seats>0 do
    local id = table.remove(seats,1)
    if not HasContestantLeftGame(id) then return id end
  end
  return roster()[1]
end
local function edges(ids,lo,hi)
  local held={}
  for _,i in ipairs(ids) do
    held[i]={}
    for b=lo,hi do held[i][b]=IsButtonPressed(i-1,b) end
  end
  return function(i,b)
    local down=IsButtonPressed(i-1,b)
    local pressed=down and not held[i][b]
    held[i][b]=down
    return pressed
  end
end
-- Use the same tab and coloured bars for a menu, a trivia card and the
-- active QAK question. Withdraw the old set before replacing its text.
local function markStake(id)
  if AvatarInteraction.DoColouredGlow_TimeTab_OnIndex then
    lit[id]=2 -- Orange for a stake. Green is reserved for awarded points.
    AvatarInteraction.DoColouredGlow_TimeTab_OnIndex(id,_UI_ScorePanel_ShaderOn,2)
  end
end
local function withdrawCard(count)
  BuzzerSounds.SetToNoButtons()
  QuestionTabSupport.WithdrawQuestion(0.5)
  AnswerBarSupport.WithdrawCustomAnswers(0.35,count)
  WaitSeconds(0.5)
end
local function presentCard(title,items)
  if items then
    QuestionTabSupport.PrepareQuestionTabWithTextString(title)
    AnswerBarSupport.PrepareAnswerBarsWithTextString(items)
  else
    QuestionTabSupport.PrepareQuestion()
    AnswerBarSupport.PrepareAnswers()
  end
  QuestionTabSupport.PresentQuestionTabWithNamedText()
  AnswerBarSupport.PresentCustomAnswers(0.25,items and #items or 4)
  WaitSeconds(0.3)
  -- The tab's opening animation can restart the teletype.
  QuestionTabSupport.ForceShowContentsOfQuestionTab()
end
