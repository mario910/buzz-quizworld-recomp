-- Choice rounds use the video wall as their backdrop. Pair the stage
-- rotation with its inverse even when the custom card path returns early.
local choiceRound = musicRound or mode == 'Globetrotter' or mode == 'Rollover'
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
  if BuzzNoRepeat then BuzzNoRepeat.customDeck = choiceRound end
  SetQuestionForCurrentIteration()
  if BuzzNoRepeat then BuzzNoRepeat.customDeck = nil end
  local pictures = mode == 'PointStealer'
  if choiceRound then
    if first then
      StartRoundBackgroundMusicPlaying()
      UI_AvatarInterface.IntroduceAllAvatars(true)
    end
    if musicRound then
      musicTurn()
    else
      CameraAngles.SetAssetCameras()
      choiceTurn()
    end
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
    local theme = musicRound and 'PointBuilder' or mode == 'PointStealer' and 'PointStealerMix' or mode == 'TopRank' and 'FastestFingerFirst' or
                  mode == 'HigherLower' and 'Eliminator' or mode == 'Globetrotter' and 'PointBuilder' or
                  mode == 'Rollover' and 'PieFight' or mode == 'Virus' and 'BoilingPoint' or
                  mode == 'PicturePerfect' and 'FastestFingerFirst' or 'OnTheSpot'
    playBumper(theme,mode,titleKey,titleText,movie,locale)
    DoBriefRoundIntroduction()
    SetTheme.SetNewTheme(theme,true)
    CameraAngles.InitCameraAngles()
    DoStandardPostIntroMultiplayerRoundSetup()
    rotated = mode=='WatchIt' or not musicRound and (choiceRound or mode == 'PointStealer' or CurrentRoundMayContainAssets())
    if rotated then Mix_Studio.RotateStageForAssets() end
    -- RoundEnd leaves the big monitor active after a score presentation.
    Icon.SetCurrentScene2d('LoadScreenViewport2d_SCENE2D')
    loop()
  end)
end
