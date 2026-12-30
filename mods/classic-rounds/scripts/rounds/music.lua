-- Music rounds share the native four-button card, clock and ranking panels.
local musicRound = mode=='TuneWarp' or mode=='NameThatTune' or mode=='NameThatArtist' or mode=='WatchIt'
local lastMovie
local function musicTurn()
  loadDeck()
  if #deck==0 then return end
  -- Keep asking about the current clip until its questions run out.
  local index=1
  if lastMovie then
    for i,card in ipairs(deck) do
      if card[9]==lastMovie then index=i;break end
    end
  end
  local q=table.remove(deck,index)
  if mode=='WatchIt' then
    if q[9] and q[9]~=lastMovie then
      lastMovie=q[9]
      BuzzerSounds.SetToNoButtons()
      CameraAngles.SetAssetCameras()
      local close=startCardMedia({[9]=lastMovie})
      local start=GetTimeNow()
      local shown=false
      while not Video.IsStreamErrored(0) do
        if Video.IsStreamDisplaying(0) then shown=true end
        if shown and not Video.IsStreamPlaying(0) then break end
        if GetTimeDifferenceSecondsNow(start)>(shown and 125 or 5) then break end
        coroutine.yield()
      end
      close()
    end
    -- Do not present the clip a second time alongside the answers.
    q={q[1],q[2],q[3],q[4],q[5],q[6],q[7]}
  end
  CameraAngles.AnimateNonAssetCamerasForRoundThatDoesNotHaveAssets()
  local ids=roster()
  local _,answers,key=playCard(q,ids,nil,15)
  local scores,hits={},0
  for _,i in ipairs(ids) do
    scores[i]=answers[i]==key and 200 or 0
    if scores[i]>0 then hits=hits+1 end
  end
  react(hits==0 and 'miss' or hits==#ids and 'perfect' or 'good')
  settle(scores)
end
