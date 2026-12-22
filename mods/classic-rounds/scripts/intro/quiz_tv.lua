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
