-- section roundBumperScript

local function playBumper(theme,mode,titleKey,titleText,movie,locale)
  local native = false
  if RoundBumpers and SetTheme and SetTheme.BrandingPanels then
    IncludeScript('RoundBumperOverlays')
    local r = RoundBumperOverlays.Rounds.default.FastestFingerFirst
    SetTheme.BrandingPanels.Add()
    RoundBumpers.Initialise(r.model,r.anim,titleKey,r.buttonTexture,r.centreDiscAnim,r.textAnim,0,1)
    native = IncludeScript('@buzz-port/disc',mode,movie == '' and (locale or '') or false,titleText)
    if not native then
      RoundBumpers.EndRoundBumpers()
      SetTheme.BrandingPanels.Remove()
    else
      SetTheme.SetNewTheme(theme,false)
      RoundBumpers.StartRoundBumper()
      -- The retail caption is modelled geometry. Keep the disc and the
      -- particle pass. The translated title has its own animation.
      Scene3d.RemoveModelFromGroup('RoundBumperViewport','DEFAULT_MODELGROUP',r.model)
      Scene3d.RemoveModelFromGroup('RoundBumperViewport','DEFAULT_MODELGROUP','MO.RB_TEXT_DUMMY')
      Mix_Studio.SetCamera('CA.CAM_RB_TITLE_CAM_A')
      ModelAnimation.StartAnimation('CA.CAM_RB_TITLE_CAM_A','CA.CAM_RB_TITLE_CAM_A.RB_TITLE_CAM_A.ANIM')
      ModelAnimation.StartAnimation('CAM_RB_TITLE_CAM_A','CAM_RB_TITLE_CAM_A.AN.RB_TITLE_CAM_A')
      Icon.SetCurrentScene2d('LoadScreenViewport2d_SCENE2D')
    end
  end
  if not native and movie == '' then return false end
  local caption, played
  local start = GetTimeNow()
  local function tick()
    local elapsed = GetTimeDifferenceSecondsNow(start)
    -- ShowAndScrollRoundBumperModelText uses the retail category, which
    -- is unrelated to these imported questions. Show the pack title instead.
    if native and not caption and not IncludeScript('@buzz-port/caption',titleText,elapsed) then
      caption = Text.PlaceCustomTextAt(0,365,640,80,2,ClipboardTextFontName,titleText)
      Text.SetTextHorizontalJustification('Centre',caption)
      Text.SetTextColour('White',caption)
    end
    coroutine.yield()
  end
  if movie ~= '' then
    -- The SDI carries the localized voice mix. Only the fallback needs video.
    if not native then Video.SetScreensToFmv() end
    Video.OpenStreamLocalised(0, movie)
    Video.PlayStream(0)
    local shown = false
    while not Video.IsStreamErrored(0) do
      if Video.IsStreamDisplaying(0) then shown = true end
      if shown and not Video.IsStreamPlaying(0) then break end
      if GetTimeDifferenceSecondsNow(start) > (shown and 45 or 5) then shown = false break end
      tick()
    end
    played = shown and not Video.IsStreamErrored(0)
    Video.CloseStream(0)
    if not native then Video.SetScreensToOff() end
  end
  if native then
    while GetTimeDifferenceSecondsNow(start) < 6 do tick() end
    if caption then Text.RemoveText(caption) else IncludeScript('@buzz-port/caption','',0) end
    WaitSeconds(RoundBumpers.ResetBumpers())
    IncludeScript('@buzz-port/disc','')
    RoundBumpers.EndRoundBumpers()
    SetTheme.BrandingPanels.Remove()
  end
  return native or played
end
-- section builtinPrelude

function BuzzStartRound(mode,titleKey,solutions,themes,movie,withMedia,locale)
local titleText = Text.GetTextFromNamedString(titleKey)
local function react(event)
  IncludeScript('@buzz-port/reaction',locale or '',event)
end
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
if mode == 'PointStealer' and withMedia then
  local file = GetCurrentRoundPackageInfo and GetCurrentRoundPackageInfo(1)
  movie = 'BQC-MX_'..(themes[string.lower(file or '')] or 'Default')..'_PS.sdi'
end
if mode == 'AllThatApply' then
local suffix, ownMovie = 'ATA',movie
local function playQuizTvIntro()
  local multiple = suffix == 'ATA'
  local round = multiple and 'AllThatApply' or 'PointStealer'
  local studio = multiple and 'BoilingPoint' or 'PointStealerMix'
  local movie = ownMovie or ''
  if withMedia and Video and Video.SetScreensToFmv and Video.SetScreensToOff and
     Video.OpenStreamLocalised and Video.PlayStream and Video.CloseStream and
     Video.IsStreamDisplaying and Video.IsStreamPlaying and Video.IsStreamErrored then
    local file = GetCurrentRoundPackageInfo and GetCurrentRoundPackageInfo(1)
    local theme = themes[string.lower(file or '')] or 'Default'
    movie = 'BQC-MX_' .. theme .. '_' .. suffix .. '.sdi'
  end
  local title = Text and Text.GetTextFromNamedString(titleKey)
  return playBumper(studio,round,titleKey,title,movie,locale)
end
local originalIntro = DoRoundIntroduction
if originalIntro then
  DoRoundIntroduction = function(name, ...)
    DoRoundIntroduction = originalIntro
    if not (DoBriefRoundIntroduction and ResumePauseMenuOverUnsafePeriod and playQuizTvIntro()) then
      return originalIntro(name, ...)
    end
    GLOBAL_RoundName = name
    ResumePauseMenuOverUnsafePeriod()
    DoBriefRoundIntroduction()
    CameraAngles.InitCameraAngles()
  end
end
-- section builtinDispatch

  if AmDoingSofaVsSofaGame == nil then AmDoingSofaVsSofaGame = function() return false end end
  if CurrentRoundMayContainAssets == nil then CurrentRoundMayContainAssets = function() return false end end
  IncludeScript('QuizSupportCode_Wait')
  IncludeScript('AllThatApplyRoundStart')
  return
end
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
local function collect(rank, limit, compare)
  local players, held = {}, {}
  local count = GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()
  local pending = 0
  for i=1,count do
    if not eliminated[i] and not HasContestantLeftGame(i) then
      players[i] = {order={}, used={}}
      if compare then
        UI_AvatarInterface.DoBuzzingFlipOn(i,stakes[step+1],'')
      end
      held[i] = {}
      pending = pending + 1
      for b=1,4 do held[i][b] = IsButtonPressed(i-1,b) end
    elseif compare and not HasContestantLeftGame(i) then
      UI_AvatarInterface.DoBuzzingFlipOn(i,0,'')
      answerFace(i,false)
    end
  end
  startClock(limit)
  local start = GetTimeNow()
  while pending > 0 and GetTimeDifferenceSecondsNow(start) < limit do
    UpdateCountdownTimer(limit-GetTimeDifferenceSecondsNow(start))
    coroutine.yield()
    for i,p in pairs(players) do
      if not p.time then
        for b=1,rank and 4 or 2 do
          local down = IsButtonPressed(i-1,b)
          if down and not held[i][b] and not p.used[b] then
            p.used[b] = true
            table.insert(p.order,b)
            if rank then
              if #p.order == 1 then UI_AvatarInterface.DoBuzzingFlipOn(i,b,'') end
              panelText(i,table.concat(p.order,'-'))
            else
              -- Confirm without giving away another contestant's answer.
              if not compare then UI_AvatarInterface.DoBuzzingFlipOn(i,0,'') end
              answerFace(i)
            end
            if not rank or #p.order == 4 then
              p.time = GetTimeDifferenceSecondsNow(start)
              pending = pending - 1
            end
            break
          end
          held[i][b] = down
        end
      end
    end
  end
  stopClock()
  if compare then
    for i=1,count do
      if not players[i] and not HasContestantLeftGame(i) then closePanel(i) end
    end
  end
  return players
end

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

-- One press per player. Frame 0 of each group is the overview. Commit the
-- next choice only once the video wall has actually displayed that frame.
local function pictureQuiz(stream, base)
  local held, locked, pending = {}, {}, 0
  local count = GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()
  for i=1,count do
    locked[i] = HasContestantLeftGame(i)
    if not locked[i] then pending = pending + 1 end
    held[i] = IsButtonPressed(i-1,0)
  end
  BuzzerSounds.SetToAllButtons()
  WaitSeconds(1)
  local correct = GetCorrectAnswerIndex()
  local function show(index)
    Video.SetNextFrame(stream,base+index)
    Wait.ForVideoFrameToBeShown(base+index)
  end
  local first = math.random(4)
  local winner
  local interval = 1.8
  for n=0,7 do
    local current = (first+n-1)%4+1
    show(current)
    if n==0 then startClock(8*interval) end
    local since = GetTimeNow()
    while GetTimeDifferenceSecondsNow(since) < interval do
      UpdateCountdownTimer((8-n)*interval-GetTimeDifferenceSecondsNow(since))
      coroutine.yield()
      local tied=0
      for i=1,count do
        local down = IsButtonPressed(i-1,0)
        if down and not held[i] and not locked[i] then
          locked[i] = true
          pending = pending - 1
          if current == correct then
            tied=tied+1
            winner=sameFrame(winner,i,tied)
          else
            UI_AvatarInterface.DoBuzzingFlipOn(i,0,'')
            answerFace(i,false)
          end
        end
        held[i] = down
      end
      if winner or pending == 0 then break end
    end
    if winner or pending == 0 then break end
  end
  BuzzerSounds.SetToNoButtons()
  stopClock()
  show(correct)
  WaitSeconds(2)
  for i=1,count do
    if locked[i] and i ~= winner and not HasContestantLeftGame(i) then closePanel(i) end
  end
  return winner
end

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
local function choose(id,options,header)
  presentCard(header,options)
  if location then
    -- The PS2 prompts address player numbers. Quiz World centres the
    -- contestants on stage (seats 2 and 3 for players 1 and 2).
    local prompts={'358600','358601','358602','358603','358604','358605','358606','358607'}
    if not travelAudio(prompts[id]) then react('where') end
  end
  local reminded=false
  local limit=mode=='Globetrotter' and 15 or 8
  startClock(limit)
  local pressed=edges({id},1,#options)
  BuzzerSounds.SetToAnswerButtonsOnly()
  local start=GetTimeNow()
  while GetTimeDifferenceSecondsNow(start)<limit and not HasContestantLeftGame(id) do
    if location then globe(-2,nil,location,options) end
    local n=limit-GetTimeDifferenceSecondsNow(start)
    if location and n<=5 and not reminded then travelAudio('358700');reminded=true end
    UpdateCountdownTimer(n)
    coroutine.yield()
    for b=1,#options do
      if pressed(id,b) then
        if location then travelAudio('358800') end
        stopClock();withdrawCard(#options);return b
      end
    end
  end
  stopClock()
  withdrawCard(#options)
  return 1
end
local function loadDeck()
  if #sourceDeck==0 then
    local file=GetCurrentRoundPackageInfo(1)
    sourceDeck=solutions[string.lower(file or '')] or {}
    if #sourceDeck==0 then
      for _,group in pairs(solutions) do
        for _,q in ipairs(group) do table.insert(sourceDeck,q) end
      end
    end
  end
  if #deck==0 then
    for j,q in ipairs(sourceDeck) do
      local k=math.random(j)
      deck[j]=deck[k]
      deck[k]=q
    end
  end
end
-- A chosen card is independent of the cached QAK question. The optional
-- trailing fields are the 1-based sheet frame, movie stem and song stem.
-- Keep stems as strings (Lua numbers on the console are single precision).
local function startCardMedia(q)
  local frame,movie,song=q[8] or 0,q[9],q[10]
  if frame==0 and not movie and not song then return end
  local visual=movie or frame>0
  if visual then
    globe(0)
    AssetPresentation.SetWantedQuestionVideoName_Internal(movie or AssetPresentation.GetPictureVideoFilename())
    AssetPresentation.OpenChangeOrCloseQuestionVideoAsNecessary_Internal()
    if movie then
      assetStrategyVideo.hasCurrentAssetCompleted=false
      assetStrategyVideo.PostQuestionSpeechPresentation()
    else
      assetStrategyPicture.StaticPictureFrameIndex=frame
      assetStrategyPicture.AspectRatioAssetName='MODEL_VIDEOWALL_ASSET_16_9'
      Video.ClearVideoTexture(0)
      Video.MapStreamToTexture(0,0)
      Video.PlayStream(0)
      Video.SetNextFrame(0,frame)
      assetStrategyPicture.PreQuestionSpeechPresentation()
    end
  end
  if song then
    assetStrategyWave.musicStreamedAudioSourceHandle=Audio.CacheSongClipSource(song..'.rsf')
    assetStrategyWave.PostQuestionSpeechPresentation()
  end
  return function()
    if song then assetStrategyWave.Closedown() end
    if visual then
      if movie then
        transitionStrategyVideoToNull.TransitOut()
      else
        transitionStrategyPictureToNull.TransitOut()
      end
      -- Wait for the delayed SetScreensToWide before opening another clip.
      WaitSeconds(Animation.GetDuration('SHADER_ANIM_JUMBOTRON_ASSET_OFF')+0.1)
      AssetPresentation.CloseQuestionVideo()
      if movie and not song then assetStrategyVideo.Closedown() end
    end
  end
end

-- A suspended Lua round stops refreshing the PC overlay. Keep it alive
-- through the answer and score animations, even at low frame rates.
local function holdCard(seconds,showGlobe)
  if not showGlobe then WaitSeconds(seconds);return end
  for i=1,4 do
    globe(-1,nil,location)
    WaitSeconds(seconds/4)
  end
  globe(-1,nil,location)
end
local function playCard(q,ids,header,limit)
  local order={1,2,3,4}
  for j=4,2,-1 do local k=math.random(j);order[k],order[j]=order[j],order[k] end
  local options,key={},1
  for i,b in ipairs(order) do
    options[i]=q[b+2]
    if b==q[7] then key=i end
  end
  presentCard(header and (header..' — '..q[2]) or q[2],options)
  local closeMedia=startCardMedia(q)
  local showGlobe=location and not q[9] and (q[8] or 0)==0
  startClock(limit)
  local pressed=edges(ids,1,4)
  local answers,fastest,pending={},nil,#ids
  local tied=false
  local start=GetTimeNow()
  BuzzerSounds.SetToAnswerButtonsOnly()
  while pending>0 and GetTimeDifferenceSecondsNow(start)<limit do
    if showGlobe then globe(-1,nil,location) end
    UpdateCountdownTimer(limit-GetTimeDifferenceSecondsNow(start))
    coroutine.yield()
    local firstFrame=not fastest
    for _,i in ipairs(ids) do
      if not answers[i] then
        for b=1,4 do
          if pressed(i,b) then
            answers[i]=b
            if mode~='Rollover' then
              UI_AvatarInterface.DoBuzzingFlipOn(i,0,'')
              answerFace(i)
            end
            pending=pending-1
            if b==key and firstFrame then
              if fastest then tied=true else fastest=i end
            end
            break
          end
        end
      end
    end
  end
  stopClock()
  BuzzerSounds.SetToNoButtons()
  AnswerBarSupport.CustomHighlightBarXofY(key,4)
  if mode=='Rollover' then scoreLight(ids[1],0) end
  for i,b in pairs(answers) do answerFace(i,b==key) end
  holdCard(1.6,showGlobe)
  if mode~='Rollover' then
    for i in pairs(answers) do closePanel(i) end
  end
  withdrawCard(4)
  if closeMedia then closeMedia() end
  return fastest,answers,key,tied
end
local function settle(scores)
  BuzzerSounds.SetToNoButtons()
  for i,p in pairs(scores) do
    SetContestantIterationScore(i,p)
    UI_AvatarInterface.DoBuzzingFlipOn(i,math.abs(p),p<0 and '-' or '+')
    scoreLight(i,p)
  end
  holdCard(1.5,mode=='Globetrotter')
  for i in pairs(scores) do closePanel(i) end
  WaitSeconds(.35)
  UI_AvatarInterface.SynchronizeAllScores()
  UI_AvatarInterface.UpdateRankings()
end
local function choiceTurn()
  loadDeck()
  if #deck==0 then return end
  local world=mode=='Globetrotter'
  local id=pilot
  if not world then id=nextSeat() end
  if id and HasContestantLeftGame(id) then id=nil end
  if not world and not id then return end
  local places,indices={},{}
  for j,q in ipairs(deck) do
    local name=q[1]~='' and q[1] or titleText
    if not indices[name] and (not world or name~=location) then
      table.insert(places,name)
      indices[name]=j
      if #places==4 then break end
    end
  end
  if #places==0 then places[1]=location;indices[location]=1 end
  if not world then
    -- Keep the stake separate from the question text and refresh it
    -- after the category menu closes, even when the player timed out.
    UI_AvatarInterface.DoBuzzingFlipOn(id,pot+200,'+')
    markStake(id)
  end
  -- The shuffled deck supplies the opening stop and the next one after
  -- an all-wrong card. Only the fastest correct player earns a choice.
  local header=id and GetContestantName(id)..'   '..titleText
  if not world then
    local prompt={
      cs='Vyber kategorii',da='Vælg en kategori',de='Wähle eine Kategorie',
      el='Διάλεξε κατηγορία',es='Elige una categoría',fi='Valitse aihe',
      fr='Choisis une catégorie',hr='Odaberi kategoriju',hu='Válassz kategóriát',
      it='Scegli una categoria',ja='カテゴリーを選んでください',ko='카테고리를 선택하세요',
      nl='Kies een categorie',no='Velg en kategori',pl='Wybierz kategorię',
      pt='Escolhe uma categoria',['pt-BR']='Escolha uma categoria',
      ru='Выбери категорию',sv='Välj en kategori',tr='Kategori seç',
      uk='Вибери категорію',zh='请选择类别'
    }
    local instruction=prompt[locale] or prompt[string.sub(locale or '',1,2)] or 'Choose a category'
    header=GetContestantName(id)..' — '..instruction..'     '..titleText..': '..(pot+200)
  end
  local k=id and #places>1 and choose(id,places,header) or 1
  local place=places[k]
  local q=table.remove(deck,indices[place])
  if world then travel(place,automaticPrompt) else panelText(id,pot+200) end
  local ids=world and roster() or {id}
  header=world and place or nil
  local fastest,answers,key,tied=playCard(q,ids,header,15)
  if world then globe(-1,nil,place) end
  local scores={}
  if world then
    local hits=0
    for _,i in ipairs(ids) do
      scores[i]=answers[i]==key and 200 or 0
      if scores[i]>0 then hits=hits+1 end
    end
    -- Equal first-frame answers score normally. Neither player gets
    -- priority simply because their controller was polled first.
    react(hits==0 and 'miss' or hits==#ids and 'perfect' or 'good')
    pilot,automaticPrompt=fastest,nil
    if tied then pilot,automaticPrompt=nil,'388400'
    elseif not fastest then automaticPrompt=next(answers) and '388900' or '388800' end
  else
    closePanel(id)
    pot=pot+200
    scores[id]=fastest and pot or 0
    if fastest then react('pot');pot=0
    elseif not IsLastRoundIteration() then react('grow') else react('close') end
  end
  settle(scores)
  if world then
    if IsLastRoundIteration() then globe(0) else globe(-1,nil,place) end
  end
end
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

-- Choice rounds use the video wall as their backdrop. Pair the stage
-- rotation with its inverse even when the custom card path returns early.
local choiceRound = mode == 'Globetrotter' or mode == 'Rollover'
local rotated = false
local function restoreStage()
  if not rotated or not IsLastRoundIteration() then return end
  Host.DisableIdling()
  Host.SetToDefaultPosition()
  Mix_Studio.RotatePodiumsToFaceAudience()
  Host.RotateStageOut()
  CameraAngles.ReturnFromAssetCamera()
  rotated = false
end

function RunIteration()
  OpenIteration()
  local first = GetRoundIterationNumber() == 1
  if first then
    CacheQuestionForCurrentIteration()
    if not choiceRound then
      AssetPresentation.ChooseAssetForNextIteration(GetCachedQuestionResourceType())
      AssetPresentation.PrepareForFirstIteration()
    end
  end
  SetQuestionForCurrentIteration()
  local pictures = mode == 'PointStealer'
  if choiceRound then
    if first then
      StartRoundBackgroundMusicPlaying()
      UI_AvatarInterface.IntroduceAllAvatars(true)
    end
    CameraAngles.SetAssetCameras()
    choiceTurn()
    restoreStage()
    if not IsLastRoundIteration() then CacheQuestionForNextIteration() end
    traceScore()
    CloseIteration()
    return
  end
  local tiles = mode == 'PicturePerfect'
  local reveal = mode == 'Virus' or tiles
  if not pictures and not reveal and mode ~= 'TopRank' then GetNumberOfAnswers = function() return 2 end end
  if not tiles and mode~='Virus' then
    QuestionTabSupport.PrepareQuestion()
    if not pictures then AnswerBarSupport.PrepareAnswers() end
  end
  AssetPresentation.LoadResourceForIteration()
  if AssetPresentation.GetCurrentAssetType() == 'picture' then
    CameraAngles.SetAssetCameras()
  else
    CameraAngles.AnimateNonAssetCamerasForRoundThatDoesNotHaveAssets()
  end
  local speech
  if not tiles then speech=LoadQuestionSpeech() end
  Wait.UntilNoOneIsSpeaking()
  if first then
    StartRoundBackgroundMusicPlaying()
    UI_AvatarInterface.IntroduceAllAvatars(true)
    WaitSeconds(1.5)
  end
  local target
  if mode=='Virus' then
    -- Selecting a victim uses the same native widgets as the question.
    -- Finish that menu before binding any question text or answer bars.
    target=chooseVirusTarget()
    local question=Text.DEBUGGetQuestionText()
    if target and question and question~='' then
      QuestionTabSupport.PrepareQuestionTabWithTextString(GetContestantName(target)..' — '..question)
    else
      QuestionTabSupport.PrepareQuestion()
    end
    AnswerBarSupport.PrepareAnswers()
  end
  if not pictures then AssetPresentation.PreQuestionSpeechPresentation() end
  if not tiles then presentCurrentQuestion(speech) end
  AssetPresentation.PostQuestionSpeechPresentation()
  local thief
  if pictures then
    AssetPresentation.PreQuestionSpeechPresentation()
    thief = pictureQuiz(0,assetStrategyPicture.StaticPictureFrameIndex)
  elseif tiles then
    tileTurn(assetStrategyPicture.StaticPictureFrameIndex)
  else
    AnswerBarSupport.PresentAnswers(0.5)
    BuzzerSounds.SetToAnswerButtonsOnly()
    if mode=='Virus' then
      virusTurn(assetStrategyPicture.StaticPictureFrameIndex,target)
    else
      judge(mode)
    end
  end
  if IsLastRoundIteration() then
    AssetPresentation.ChooseAssetForNextIteration('null')
  else
    CacheQuestionForNextIteration()
    AssetPresentation.ChooseAssetForNextIteration(GetCachedQuestionResourceType())
  end
  QuestionTabSupport.WithdrawQuestion(0.5)
  if not pictures then AnswerBarSupport.WithdrawAnswers(0.35) end
  AssetPresentation.ClosedownCurrentAsset()
  if pictures then stealPoints(thief) end
  if (pictures or reveal or mode == 'HigherLower') and not IsLastRoundIteration() then
    -- The outgoing shader schedules Video.SetScreensToWide on a timer.
    -- Finish that transition before switching to the next picture.
    WaitSeconds(Animation.GetDuration('SHADER_ANIM_JUMBOTRON_ASSET_OFF') + 0.1)
  end
  restoreStage()
  traceScore()
  CloseIteration()
end

function startScript()
  local env = getfenv(play)
  local factory = setmetatable({coroutine = {create = function(fn) return fn end}}, {__index = env})
  setfenv(play, factory)
  play()
  setfenv(play, env)
  local loop = setfenv(assert(factory.coroutineScript), env)
  coroutineScript = coroutine.create(function()
    -- The host mounts the default pics001 sheet unless the round requests pics002.
    DoStandardPreIntroMultiplayerRoundSetup(mode == 'PointStealer' and 'pics002' or nil, GetCurrentRoundInGame()==1)
    GLOBAL_RoundName = 'PointsBuilder'
    ResumePauseMenuOverUnsafePeriod()
    local theme = mode == 'PointStealer' and 'PointStealerMix' or mode == 'TopRank' and 'FastestFingerFirst' or
                  mode == 'HigherLower' and 'Eliminator' or mode == 'Globetrotter' and 'PointBuilder' or
                  mode == 'Rollover' and 'PieFight' or mode == 'Virus' and 'BoilingPoint' or
                  mode == 'PicturePerfect' and 'FastestFingerFirst' or 'OnTheSpot'
    playBumper(theme,mode,titleKey,titleText,movie,locale)
    DoBriefRoundIntroduction()
    SetTheme.SetNewTheme(theme,true)
    CameraAngles.InitCameraAngles()
    DoStandardPostIntroMultiplayerRoundSetup()
    rotated = choiceRound or mode == 'PointStealer' or CurrentRoundMayContainAssets()
    if rotated then Mix_Studio.RotateStageForAssets() end
    -- RoundEnd leaves the big monitor active after a score presentation.
    Icon.SetCurrentScene2d('LoadScreenViewport2d_SCENE2D')
    loop()
  end)
end
-- section finish
end
