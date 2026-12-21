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
