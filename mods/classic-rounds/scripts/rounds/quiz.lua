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
