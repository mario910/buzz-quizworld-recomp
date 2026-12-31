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
-- Quiz World caches a separate placeholder even when this round chooses
-- its own card. Only the displayed card belongs in the shared history.
local function takeCard(index)
  local q=table.remove(deck,index or #deck)
  if q and q.history and BuzzNoRepeat and BuzzNoRepeat.pick then BuzzNoRepeat.pick(q.history) end
  return q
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
    local least
    for _,q in ipairs(sourceDeck) do
      local count=q.history and BuzzNoRepeat and BuzzNoRepeat.plays and BuzzNoRepeat.plays(q.history) or 0
      if not least or count<least then deck={};least=count end
      if count==least then
        local j=#deck+1
        local k=math.random(j)
        deck[j]=deck[k]
        deck[k]=q
      end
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
