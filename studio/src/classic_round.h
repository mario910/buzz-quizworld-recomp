#pragma once

// Compiled by Quiz World in the pack's Lua environment. Keep the title's
// stage, asset loader, question tabs, avatar scores and round transitions.
constexpr char classicScript[] = R"lua(
IncludeScript('PointsBuilderRoundPS3')
local play = startScript
local eliminated, step = {}, 0
local function label(x,y,value)
  local h = Text.PlaceCustomTextAt(x,y,330,170,1,ClipboardTextFontName,value)
  Text.SetTextHorizontalJustification('Left',h)
  Text.SetTextColour('White',h)
  return h
end

local function collect(rank, limit, timer)
  local players, held = {}, {}
  local count = GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()
  local pending = 0
  for i=1,count do
    if not eliminated[i] and not HasContestantLeftGame(i) then
      players[i] = {order={}, used={}}
      if rank then players[i].progress = label(165,225+i*32,GetContestantName(i)..'  -') end
      held[i] = {}
      pending = pending + 1
      for b=1,4 do held[i][b] = IsButtonPressed(i-1,b) end
    end
  end
  local start = GetTimeNow()
  local left = limit + 1
  while pending > 0 and GetTimeDifferenceSecondsNow(start) < limit do
    local remaining = math.ceil(limit-GetTimeDifferenceSecondsNow(start))
    if left ~= remaining then
      Text.SetTextString(tostring(remaining),timer)
      left = remaining
    end
    coroutine.yield()
    for i,p in pairs(players) do
      if not p.time then
        for b=1,rank and 4 or 2 do
          local down = IsButtonPressed(i-1,b)
          if down and not held[i][b] and not p.used[b] then
            p.used[b] = true
            table.insert(p.order,b)
            if rank then Text.SetTextString(GetContestantName(i)..'  '..table.concat(p.order,' '),p.progress) end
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
  return players
end

local function judge(mode)
  local rank = mode == 'TopRank'
  local compare = mode == 'HigherLower'
  local note = mode == 'FactOrFiction' and solutions[Text.DEBUGGetQuestionText()] or ''
  local key = {IsAnswerCorrect(1) and 1 or 2}
  if rank then
    for i=1,4 do key[i] = GetShuffledAnswerIndex(i) end
  end
  local title = label(165,compare and 358 or 125,titleText)
  local timer = label(305,410,' ')
  local players = collect(rank,rank and 30 or 15,timer)
  Text.RemoveText(timer)
  BuzzerSounds.SetToNoButtons()
  Text.RemoveText(title)
  local fastest, survivors = 31, 0
  for i,p in pairs(players) do
    if p.progress then Text.RemoveText(p.progress) end
    p.hits = 0
    for j,b in ipairs(p.order) do
      if b == key[j] then p.hits = p.hits + 1 end
    end
    if p.hits == #key then
      fastest = math.min(fastest,p.time)
      survivors = survivors + 1
    elseif compare then eliminated[i] = true end
  end
  if compare then step = step + 1 end
  for i,p in pairs(players) do
    local points = 0
    if rank then
      points = 50*p.hits
      if p.hits == 4 and p.time == fastest then points = points + 50 end
    elseif p.hits == 1 then
      points = compare and ({50,75,100,150})[step] or 100
    end
    SetContestantIterationScore(i,points)
    UI_AvatarInterface.DoBuzzingFlipOn(i,points,'+')
  end
  if survivors == 0 or step == 4 then eliminated,step = {},0 end
  local answer = rank and table.concat(key,' > ') or Text.DEBUGGetAnswerText(key[1])
  local reveal = label(165,compare and 358 or 125,answer..'  '..note)
  WaitSeconds(note == '' and 3 or 6)
  Text.RemoveText(reveal)
  for i in pairs(players) do UI_AvatarInterface.DoBuzzingFlipOff(i) end
  WaitSeconds(0.35)
  UI_AvatarInterface.SynchronizeAllScores()
  UI_AvatarInterface.UpdateRankings()
end

function RunIteration()
  OpenIteration()
  local first = GetRoundIterationNumber() == 1
  if first then
    CacheQuestionForCurrentIteration()
    AssetPresentation.ChooseAssetForNextIteration(GetCachedQuestionResourceType())
    AssetPresentation.PrepareForFirstIteration()
  end
  SetQuestionForCurrentIteration()
  if mode ~= 'TopRank' then GetNumberOfAnswers = function() return 2 end end
  QuestionTabSupport.PrepareQuestion()
  AnswerBarSupport.PrepareAnswers()
  AssetPresentation.LoadResourceForIteration()
  if AssetPresentation.GetCurrentAssetType() == 'picture' then
    CameraAngles.SetAssetCameras()
  else
    CameraAngles.AnimateNonAssetCamerasForRoundThatDoesNotHaveAssets()
  end
  local speech = LoadQuestionSpeech()
  Wait.UntilNoOneIsSpeaking()
  if first then
    StartRoundBackgroundMusicPlaying()
    UI_AvatarInterface.IntroduceAllAvatars(true)
    WaitSeconds(1.5)
  end
  AssetPresentation.PreQuestionSpeechPresentation()
  local voice = QuestionTabSupport.PresentQuestion(speech,true,nil,nil)
  if voice then Wait.ForSpeechToFinish(voice) end
  if not voice then
    while not HasTeletypeQuestionTextFinished() do coroutine.yield() end
  end
  AssetPresentation.PostQuestionSpeechPresentation()
  AnswerBarSupport.PresentAnswers(0.5)
  BuzzerSounds.SetToAnswerButtonsOnly()
  judge(mode)
  if IsLastRoundIteration() then
    AssetPresentation.ChooseAssetForNextIteration('null')
  else
    CacheQuestionForNextIteration()
    AssetPresentation.ChooseAssetForNextIteration(GetCachedQuestionResourceType())
  end
  QuestionTabSupport.WithdrawQuestion(0.5)
  AnswerBarSupport.WithdrawAnswers(0.35)
  AssetPresentation.ClosedownCurrentAsset()
  if mode == 'HigherLower' and not IsLastRoundIteration() then
    -- The outgoing shader schedules Video.SetScreensToWide on a timer.
    -- Finish that transition before switching to the next picture.
    WaitSeconds(Animation.GetDuration('SHADER_ANIM_JUMBOTRON_ASSET_OFF') + 0.1)
  end
  if IsLastRoundIteration() and CurrentRoundMayContainAssets() then
    Host.DisableIdling()
    Host.SetToDefaultPosition()
    Mix_Studio.RotatePodiumsToFaceAudience()
    Host.RotateStageOut()
    CameraAngles.ReturnFromAssetCamera()
  end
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
    DoStandardPreIntroMultiplayerRoundSetup(nil, GetCurrentRoundInGame()==1)
    GLOBAL_RoundName = 'PointsBuilder'
    ResumePauseMenuOverUnsafePeriod()
    local theme = mode == 'TopRank' and 'FastestFingerFirst' or
                  mode == 'HigherLower' and 'Eliminator' or 'OnTheSpot'
    playBumper(theme,mode,titleKey,titleText,movie)
    DoBriefRoundIntroduction()
    SetTheme.SetNewTheme(theme,true)
    CameraAngles.InitCameraAngles()
    DoStandardPostIntroMultiplayerRoundSetup()
    if CurrentRoundMayContainAssets() then Mix_Studio.RotateStageForAssets() end
    -- RoundEnd leaves the big monitor active after a score presentation.
    Icon.SetCurrentScene2d('LoadScreenViewport2d_SCENE2D')
    loop()
  end)
end
)lua";

// Shared by the classic and Quiz TV round entry points.
constexpr char roundBumperScript[] = R"lua(
local function playBumper(theme,mode,titleKey,titleText,movie)
  local native = false
  if RoundBumpers and SetTheme and SetTheme.BrandingPanels then
    IncludeScript('RoundBumperOverlays')
    local r = RoundBumperOverlays.Rounds.default.FastestFingerFirst
    SetTheme.BrandingPanels.Add()
    RoundBumpers.Initialise(r.model,r.anim,titleKey,r.buttonTexture,r.centreDiscAnim,r.textAnim,0,1)
    native = IncludeScript('@buzz-port/disc',mode)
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
)lua";
