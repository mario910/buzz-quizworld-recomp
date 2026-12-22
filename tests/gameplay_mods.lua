-- Exercise the host adapter with the real example entry points on Lua 5.1.
local function source(path)
    local f = assert(io.open(path, 'rb'))
    local s = f:read('*a')
    f:close()
    return s
end
local loadApi = assert(loadstring(assert(source('port/gameplay_api.h'):match('R"lua%((.-)%)lua"'))))
loadApi()
local function add(id, event, declarations)
    local root = os.getenv('BUZZ_MODS_DIR') or '../buzz-mods/mods'
    local function expand(path)
        return (source(root..'/'..id..'/'..path):gsub('Buzz%.include%("([^"]+)"%)', expand))
    end
    local src = expand('scripts/init.lua')
    local entry = assert(loadstring('return function(Buzz)\n'..src..'\nend'))()
    BuzzGameplay.extension(id, event ~= '' and {[event]=true} or {}, declarations or {}, entry)
    assert(BuzzGameplay.loaded(id))
end
local function install(round)
    loadApi()
    BuzzGameplay.install(round)
end
do
    local attempts = 0
    for i=1,3 do
        if BuzzGameplay.begin('rejected', 'test.event') then attempts = attempts + 1 end
        if BuzzGameplay.begin('winner', 'test.event') then
            BuzzGameplay.register('winner', 'test.event', function() return 1 end)
        end
        assert(not BuzzGameplay.begin('conflict', 'test.event'))
    end
    assert(attempts == 1)
end
-- Pie Fight replaces the engine award before the score panels open.
local players, lives, totals, shown, answered, left, calculated
function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return players end
function GetContestantTotalPointsForGame(c) return totals[c] end
function GetContestantNumberOfLives(c) return lives[c] end
function HasContestantLeftGame(c) return left[c] end
function SetContestantIterationScore(c, amount)
    totals[c], shown[c] = totals[c] + amount, amount
end
function SetContestantAnswered(c) answered[c] = true end
function ClearContestantAnsweredState(c) answered[c] = false end
function CalculatePositions() calculated = calculated + 1 end
function AllocatePies() end
function DoPieFightInterface() return true end
local function display() assert(calculated == 1) end
UI_AvatarInterface = {ShowScoresGainedSequential = display}
function TidyUpAtEndOfPieFight()
    UI_AvatarInterface.ShowScoresGainedSequential()
    UI_AvatarInterface.ShowScoresGainedSequential()
end
local original = AllocatePies
install("pie")
assert(original == AllocatePies)
add('pie-scoring', 'pie.scoring')
install("pie")
install("pie")
local function begin(n)
    players, lives, totals, shown, answered, left, calculated = n, {}, {}, {}, {}, {}, 0
    for c = 1, n do lives[c], totals[c] = 2, c * 100 end
    AllocatePies()
end
local function check(points)
    for c = 1, players do SetContestantIterationScore(c, 250) end
    TidyUpAtEndOfPieFight()
    assert(UI_AvatarInterface.ShowScoresGainedSequential == display)
    for c, award in ipairs(points) do
        assert(totals[c] == c * 100 + award and shown[c] == award)
        assert(answered[c] == (award > 0))
    end
end
for n, points in ipairs({
    {1000, 0}, {1000, 500, 0}, {1000, 500, 250, 0},
    {1000, 750, 500, 250, 0}, {1000, 800, 600, 400, 200, 0},
    {1000, 830, 660, 490, 330, 160, 0}, {1000, 840, 720, 580, 440, 300, 160, 0}
}) do
    begin(n + 1)
    for c = players, 2, -1 do
        lives[c] = 0
        assert(DoPieFightInterface())
    end
    check(points)
end
begin(6)
left[3] = true
DoPieFightInterface()
lives[2], lives[5] = 0, 0
DoPieFightInterface()
lives[4] = 1
check({1000, 400, 0, 600, 400, 1000})

-- Over the Edge only changes a timeout when literally nobody answered.
local correct, wrong, gave, solo, observed
OverTheEdgeCommentary = {
    HasAContestantAnsweredCorrectlyThisIteration = function() return correct end,
    HasAContestantAnsweredIncorrectlyThisIteration = function() return wrong end
}
function AmDoingSingleplayerGame() return solo end
function RemoveOneLifeFromContestant(c) lives[c] = lives[c] - 1 end
function ContestantGaveAnswer(c) return gave[c] end
function UpdateLocalContestantStats()
    observed = {}
    for c = 1, players do observed[c] = ContestantGaveAnswer(c) end
    return 17
end
function ZoomToRelevantContestantAndColourRisers(c)
    return ContestantGaveAnswer(c), OverTheEdgeCommentary.HasAContestantAnsweredIncorrectlyThisIteration()
end
function UpdateRiserColours(c) return ContestantGaveAnswer(c) end
local stock = UpdateLocalContestantStats
install('eliminator')
assert(stock == UpdateLocalContestantStats)
add('no-answer', 'eliminator.no_answers')
install('eliminator')
install('eliminator')
local function setup(n)
    players, left, lives, contestantStats, gave = n, {}, {}, {}, {}
    for c = 1, n do
        lives[c] = 3
        contestantStats[c] = {AliveAtStartOfIteration = true}
    end
    correct, wrong, solo = false, false, false
end
for n = 2, 8 do
    setup(n)
    lives[2] = 1
    assert(UpdateLocalContestantStats() == 17)
    assert(observed[1] and not observed[2])
    assert(lives[1] == 2 and lives[2] == 1)
    local answer, red = ZoomToRelevantContestantAndColourRisers(1)
    assert(answer and red and not ContestantGaveAnswer(1))
    assert(UpdateRiserColours(1))
    assert(not ZoomToRelevantContestantAndColourRisers(1))
end
setup(4)
left[1], contestantStats[2].AliveAtStartOfIteration = true, false
UpdateLocalContestantStats()
assert(lives[1] == 3 and lives[2] == 3 and lives[3] == 2 and lives[4] == 2)
for i = 1, 4 do
    setup(4)
    correct, wrong, solo, gave[4] = i == 1, i == 2, i == 3, i == 4
    UpdateLocalContestantStats()
    for c = 1, 4 do assert(lives[c] == 3) end
end

-- A failure on the last contestant must leave all native awards unchanged.
BuzzGameplay = nil
loadApi()
AllocatePies = original
function DoPieFightInterface() end
function TidyUpAtEndOfPieFight() UI_AvatarInterface.ShowScoresGainedSequential() end
UI_AvatarInterface.ShowScoresGainedSequential = function() end
BuzzGameplay.register('test', 'pie.scoring', function(ctx)
    if ctx.contestant == 2 then error('bad callback') end
    return 100
end)
assert(not pcall(BuzzGameplay.register, 'duplicate', 'pie.scoring', function() return 0 end))
install('pie')
begin(2)
SetContestantIterationScore(1, 200)
SetContestantIterationScore(2, 300)
TidyUpAtEndOfPieFight()
assert(totals[1] == 300 and totals[2] == 500 and calculated == 0)
UpdateLocalContestantStats = stock
setup(4)
BuzzGameplay.register('test2', 'eliminator.no_answers', function(ctx)
    if ctx.contestant == 4 then return 'invalid' end
    return true
end)
install('eliminator')
UpdateLocalContestantStats()
for c = 1, 4 do assert(lives[c] == 3) end

-- The optional support provider rebinds layouts after a script reload.
BuzzGameplay = nil
loadApi()
local eight = false
function AmDoing8PlayerGame() return eight end
local function newTabs()
    QuestionTabSupport = {
        SetInFullMode_4UP=function() return 4 end,
        SetInFullMode_8UP=function() return 8 end,
        SetInClockMode_4UP=function() return 4 end,
        SetInClockMode_8UP=function() return 8 end
    }
end
newTabs()
install('support')
assert(not QuestionTabSupport.buzzEightPlayerHooked)
add('eight-player-rounds','round.support',{['modifyArgs:Model.SetPosition']=true})
for n=2,8 do
    -- A 5-8 player game can start with just two to four contestants.
    eight, players = true, n
    newTabs()
    install('support')
    local fn = QuestionTabSupport.SetInClockMode_4UP
    install('pie')
    assert(fn == QuestionTabSupport.SetInClockMode_4UP)
    assert(fn() == (n > 4 and 8 or 4))
    assert(QuestionTabSupport.SetInFullMode_4UP() == fn())
    eight = false
    assert(fn() == 4)
end

local seat, camera
Studio = {SetCamera=function(name) camera=name end}
Model = {SetPosition=function(_, name) return name end,
         SetPositionUsingTrackingNode=function(_, name) seat=name end}
Host = {SetToRoundPosition=function(name) return name end}
PointStealer = {RunPointStealingJudgement=function() return 'original' end}
PassTheBomb = {currentBombSeatIndex=8}
install('support')
for n=2,8 do
    eight = n > 4
    seat, camera = nil, nil
    PassTheBomb.currentBombSeatIndex=n
    Studio.SetCamera('CAMERA_PASSTHEBOMB')
    if eight then assert(seat == 'MODEL_SET_STAGERISER_'..n)
    else assert(camera == 'CAMERA_PASSTHEBOMB') end
    assert(Host.SetToRoundPosition('Eliminator') == (eight and 'Default' or 'Eliminator'))
    assert(Model.SetPosition('MODEL_HOST','DUMMY_PIE_FIGHT_0'..n) ==
           'DUMMY_PIE_FIGHT_0'..(eight and n-4 or n))
    if not eight then assert(PointStealer.RunPointStealingJudgement() == 'original') end
end

add('pie-scoring','pie.scoring')
add('no-answer','eliminator.no_answers')
add('double-points','',{['modifyReturn:BuzzPie.points']=true})
for n=2,8 do
    install('pie')
    install('pie')
    assert(BuzzPie.points({players=n, contestant=1, place=1})==2000)
    assert(BuzzPie.points({players=n, contestant=n, place=n})==0)
end
