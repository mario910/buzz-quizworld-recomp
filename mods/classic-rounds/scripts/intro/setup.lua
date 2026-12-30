local titleText = Text.GetTextFromNamedString(titleKey)
-- Rotate spoken results without consuming the question shuffle's random stream.
-- Only single-choice rounds can infer that everyone scored from 'perfect'.
local function resultCommentator()
  local offset=({WatchIt=0,TuneWarp=1,NameThatTune=2,NameThatArtist=3,Globetrotter=1})[mode]
  local praise=offset and {'right','correct','points','good'} or {'right','correct','good'}
  local variants={good=praise}
  if offset then
    variants.perfect={'everyone','perfect'}
    variants.miss={'miss','noPoints'}
  end
  local index={}
  local last,repeats
  return function(event)
    local choices=variants[event]
    if choices then
      repeats=event==last and repeats+1 or 1
      last=event
      -- Give the score panels a beat on long runs of the same outcome.
      if repeats%3==0 then return end
      index[event]=(index[event] or offset or 0)%#choices+1
      event=choices[index[event]]
    end
    IncludeScript('@buzz-port/reaction',locale or '',event)
  end
end
local react=resultCommentator()
local function traceScore()
  if IncludeScript and IncludeScript('@buzz/trace')==1 then
    IncludeScript('@buzz/log/scored/'..mode..'/'..tostring(IsLastRoundIteration()))
  end
end
local function alias(t,to,from)
  if type(t)=='table' and t[to]==nil then t[to]=t[from] end
end
-- The native time tab uses buzzer IDs. Clear its shader before reusing a
-- panel for choices, stakes or another player's turn.
local lit={}
local function scoreLight(i,delta)
  local glow=AvatarInteraction.DoColouredGlow_TimeTab_OnIndex
  if lit[i] and glow then glow(i,_UI_ScorePanel_ShaderOff,lit[i]) end
  lit[i]=nil
  if delta==0 then
    -- As in the retail rating panel, stop the shader too. Hiding the
    -- model alone leaves its last colour on the next answer.
    if AvatarInteraction.DoShaderAnimation then
      AvatarInteraction.DoShaderAnimation(i,_UI_ModelRef_ScorePanel,_UI_ScorePanel_ShaderOff,true)
    end
    return
  end
  -- Button zero uses the blue material. Losses use native red text.
  if glow and delta>0 then
    lit[i]=3
    glow(i,_UI_ScorePanel_ShaderOn,lit[i])
  end
  local tint=AvatarInteraction.SetTextTransitionColourMorph
  if tint then
    local color=delta>0 and 'Green' or 'Red'
    tint(i,_UI_Panel2D_PointDiff,color,'White',1.5)
    tint(i,_UI_Panel2D_PosOrNeg,color,'White',1.5)
  end
end
function BuzzAliasRoundTables()
  for name,like in pairs({AllThatApply='BoilingPoint',PointStealer='PointStealerMix',
                          Globetrotter='PointBuilder',Rollover='PointBuilder',Virus='PointBuilder',PicturePerfect='PointBuilder',
                          TopRank='PointBuilder',HigherLower='PointBuilder',FactOrFiction='PointBuilder'}) do
    if SetTheme then alias(SetTheme.Resources,name,like) end
    if Mix_Studio_Lighting then
      alias(Mix_Studio_Lighting.CutsceneNames,name,like)
      alias(Mix_Studio_Lighting.CutsceneNames,name..'Intro',like..'Intro')
    end
    if RoundBumperOverlays then alias(RoundBumperOverlays.Rounds,name,like) end
  end
  -- Native question/answer handles can be reused across pack files. Bind
  -- the current localized strings to the existing widgets in display order.
  local tab = QuestionTabSupport
  if tab and tab.PrepareQuestion and tab.PrepareQuestion ~= BuzzPrepareQuestion then
    local prepare = tab.PrepareQuestion
    BuzzPrepareQuestion = function(...)
      local question = Text.DEBUGGetQuestionText()
      if not question or question == '' then return prepare(...) end
      tab.PrepareQuestionTabWithTextString(question)
    end
    tab.PrepareQuestion = BuzzPrepareQuestion
  end
  local bars = AnswerBarSupport
  if bars and bars.PrepareAnswers and bars.PrepareAnswers ~= BuzzPrepareAnswers then
    local prepare = bars.PrepareAnswers
    BuzzPrepareAnswers = function(...)
      local answers = {}
      for i=1,GetNumberOfAnswers() do
        answers[i] = Text.DEBUGGetAnswerText(i)
        if not answers[i] or answers[i] == '' then return prepare(...) end
      end
      if mode=='TopRank' or mode=='AllThatApply' then
        for i,text in ipairs(answers) do answers[i]='['..i..']  '..text end
      end
      if mode=='HigherLower' and answers[1]=='A' and answers[2]=='B' then
        local sides={
          cs={'Vlevo','Vpravo'},da={'Venstre','Højre'},de={'Links','Rechts'},
          el={'Αριστερά','Δεξιά'},es={'Izquierda','Derecha'},fi={'Vasen','Oikea'},
          fr={'Gauche','Droite'},hr={'Lijevo','Desno'},hu={'Bal','Jobb'},
          it={'Sinistra','Destra'},ja={'左','右'},ko={'왼쪽','오른쪽'},
          nl={'Links','Rechts'},no={'Venstre','Høyre'},pl={'Po lewej','Po prawej'},
          pt={'Esquerda','Direita'},ru={'Слева','Справа'},sv={'Vänster','Höger'},
          tr={'Sol','Sağ'},uk={'Ліворуч','Праворуч'},zh={'左','右'}
        }
        answers=sides[string.sub(locale or '',1,2)] or {'Left','Right'}
      end
      bars.PrepareAnswerBarsWithTextString(answers)
    end
    bars.PrepareAnswers = BuzzPrepareAnswers
  end
  if mode ~= 'AllThatApply' then return end
  if Wait and Wait.ForJudgementEnd_DisplayingAnsweredContestantViewportsAndTimes then
    -- Retail mini-answer icons can be absent on QW. Mirror live toggles
    -- into the native score tab, which stays open for cumulative scoring.
    Wait.ForJudgementEnd_DisplayingTimesForTopRank = function()
      local previous={}
      Wait.ForJudgementEnd_DisplayingAnsweredContestantViewportsAndTimes(function()
        for i=1,GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
          if not HasContestantLeftGame(i) then
            local picks={}
            for j=1,GetNumberOfAnswers() do
              if DidContestantPickAnswerButtonX(i,j) then table.insert(picks,j) end
            end
            local selected=#picks>0 and table.concat(picks,', ') or '-'
            if selected~=(previous[i] or '-') then
              if not previous[i] then UI_AvatarInterface.DoBuzzingFlipOn(i,0,'') end
              AvatarInteraction.Update_AvatarFaceText(i,_UI_Panel2D_PointDiff,selected)
              previous[i]=selected
            end
          end
        end
      end)
    end
  end
  -- The old reveal gates its scoring on animated mini-answer icons. A QW
  -- avatar with no icons can still have a valid native buzzer selection.
  local ui = UI_AvatarInterface
  if ui and ui.DoCumulativeScoringOnMultipleAnswers and
      ui.DoCumulativeScoringOnMultipleAnswers ~= BuzzScoringReveal then
    local reveal = ui.DoCumulativeScoringOnMultipleAnswers
    BuzzScoringReveal = function(...)
      local counts = {}
      for i = 1, GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
        if not HasContestantLeftGame(i) then
          local count = 0
          for j = 1, GetNumberOfAnswers() do
            if DidContestantPickAnswerButtonX(i, j) then count = count + 1 end
          end
          counts[i] = count
        end
      end
      -- Keep the original reveal, avatar update and running-total commit
      -- together. SetContestantIterationScore ADDS to the round total:
      -- writing a "corrected" score after the reveal can award it twice.
      local gave = ContestantGaveAnswer
      local icons = AvatarInteraction.GetNumberOfMiniAnswers
      ContestantGaveAnswer = function(i) return (counts[i] or 0) > 0 or gave(i) end
      AvatarInteraction.GetNumberOfMiniAnswers = function(i)
        return math.max(counts[i] or 0, icons(i))
      end
      local commit=SetContestantIterationScore
      SetContestantIterationScore=function(i,delta)
        commit(i,delta)
        if counts[i] then scoreLight(i,delta) end
      end
      reveal(...)
      SetContestantIterationScore=commit
      local earned,all=false,true
      for i in pairs(counts) do
        scoreLight(i,0)
        if GetContestantIterationScore(i)>0 then earned=true else all=false end
      end
      react(not earned and 'miss' or all and 'perfect' or 'good')
      traceScore()
      AvatarInteraction.GetNumberOfMiniAnswers = icons
      ContestantGaveAnswer = gave
    end
    ui.DoCumulativeScoringOnMultipleAnswers = BuzzScoringReveal
  end
end
BuzzAliasRoundTables()
if not BuzzIncludeHooked then
  BuzzIncludeHooked = true
  local include = IncludeScript
  IncludeScript = function(name,...)
    local result = {include(name,...)}
    BuzzAliasRoundTables()
    return unpack(result)
  end
end
