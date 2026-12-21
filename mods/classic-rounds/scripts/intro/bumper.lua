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
