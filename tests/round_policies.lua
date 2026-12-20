-- Run from the repository root with Lua 5.1. Load the exact policies compiled into the port.
local file = assert(io.open("port/frontend_policy.cpp", "rb"))
local source = file:read("*a")
file:close()
local function install(name)
    local chunk = assert(source:match(name .. '_policy%[%]=R"lua%((.-)%)lua";'))
    assert(loadstring(chunk))()
end

local game, round, index = "p103PackGame4p", "PointBuilder", 1
BuzzRoundFix_p103PackGame4p = "PointBuilder=20,PieFight=1"
Menu = {Callbacks = {SetGameLaunch = function(_, params) return params[1] end}}
local function add(_, item) return item end
Menu_Instance = {AddMenuItem = add}
Menu.Home = {
    SetGameLaunchParams = function() end,
    BuildMenu = function() end,
    GetPackList = function(name)
        if not name then error("missing pack") end
        return Menu_Instance:AddMenuItem({_ActivationParam = {"GAMEPLAN_PACK_4P", name, false}})
    end
}
function GetCurrentRoundName() return round end
function GetCurrentRoundInGame() return index end
function GetRoundQuestionPlanScriptName() return "original" end
local plans, asked, active, limit = {}, {}, ""
function AddGamePlanRounds() end
function SetNumberOfRoundIterations(n) limit = n end
function IncludeScript(path, flags, count)
    if path == "@buzz/trace" then return 0 end
    local action, key = path:match("^@buzz/(%a+)/?(.*)$")
    if action == "add" then plans[key] = {flags, count}
    elseif action == "start" then active, asked = key, {}
    elseif action == "reset" then asked = {}
    elseif action == "round" then return unpack(plans[active .. "/" .. key] or {0, 0})
    elseif action == "seen" then
        if asked[key] then return 1 end
        asked[key] = true
        return 0
    else error("Unexpected include: " .. path) end
end
local resources = {}
function CreateRoundQuestionPlan() resources = {} end
function AddRoundQuestionPlanOrder(_, op, kind)
    if op == "QUORDER_ADDPREFERREDRESOURCETYPE" then table.insert(resources, kind) end
end
function StoreRoundQuestionPlan() assert(#resources >= 8 and #resources % 8 == 0) end
local completed = 0
AnswerBarSupport = {
    PresentAnswers = function(time, style) return style or time end,
    PauseAnswersTeletype = function() end,
    FinishAnswersTeletype = function() completed = completed + 1 end,
    WithdrawAnswers = function() end
}
install("rounds")
install("register_plan")
AddGamePlanRounds(game, "PointBuilder", 3)
AddGamePlanRounds(game, "PieFight", 4)
BuzzRoundFix_p103PackGame4p = nil -- gameplay has a separate environment
install("rounds")
local pack = Menu.Home.GetPackList(game)
assert(pack._ActivationCallback == Menu.Home.SetGameLaunchParams and pack._DynamicSubMenu == Menu.Home.BuildMenu)
assert(pack._ActivationParam[2] == game and pack._ActivationParam[3] == "GAMEPLAN_PACK_8P")
assert(pack._ActivationParam[4] == "p103PackGame8p")
assert(Menu.Home.GetPackList("p100PackGame4p")._DynamicSubMenu == nil)
assert(Menu_Instance.AddMenuItem == add and not pcall(Menu.Home.GetPackList))
assert(Menu_Instance.AddMenuItem == add)
assert(Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", "other"}) == "GAMEPLAN_PACK_4P")
assert(Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", game}) == "GAMEPLAN_DEFAULT")
local script = GetRoundQuestionPlanScriptName()
assert(limit == 3)
IncludeScript(script)
for _, kind in ipairs(resources) do assert(kind == 1) end
assert(AnswerBarSupport.PresentAnswers() == "RevealText")
AnswerBarSupport.WithdrawAnswers()
assert(completed == 1)
index, round = 2, "PieFight"
assert(AnswerBarSupport.PresentAnswers(10, "RevealText") == 0.5)

assert(Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", "p100PackGame4p"}) == "GAMEPLAN_PACK_4P")
BuzzRoundFix_p103PackGame4p = "PointBuilder=1,PointBuilder=4"
install("register_plan")
AddGamePlanRounds(game, "PointBuilder", 2)
AddGamePlanRounds(game, "PointBuilder", 3)
Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", game})
index, round = 1, "PointBuilder"
assert(BuzzRoundFix.currentSettings() == 1)
index = 2
assert(BuzzRoundFix.currentSettings() == 4)

-- Each resource subset, with and without gradual reveal, on both launch paths.
-- Only unrestricted defaults can still use the original resource plan.
local types = {"PointBuilder", "TriggerFinger", "FastestFingerFirst", "OnTheSpot",
    "PassTheBomb", "PieFight", "Eliminator", "BoilingPoint", "BetIt", "PointStealerMix", "FinalCountdown"}
local textOnly = {PassTheBomb=true, PieFight=true, Eliminator=true, BoilingPoint=true,
    OnTheSpot=true, FinalCountdown=true}
local resourceBits = {[0]=1, [1]=4, [2]=8, [3]=2}
-- The text-only bit is cleared at registration even outside custom quizzes.
function AddRoundType(...) return select(17, ...) end
install("rounds")
Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", "p100PackGame4p"})
for name in pairs(textOnly) do
    round = name
    local args = {[2]=name, [17]=1}
    assert(AddRoundType(unpack(args, 1, 17)) == 0)
    local path = GetRoundQuestionPlanScriptName()
    IncludeScript(path)
    assert(#resources == 8)
    for _, kind in ipairs(resources) do assert(kind == 0) end
end
for _, mode in ipairs({"4p", "8p"}) do
    local name = "p104PackGame" .. mode
    local plan, entries = {}, {}
    for _, kind in ipairs(types) do
        if mode == "4p" or kind ~= "PassTheBomb" then
            for flags = 1, 31 do
                if flags ~= 16 then
                    table.insert(plan, kind .. "=" .. flags)
                    table.insert(entries, {kind, flags})
                end
            end
        end
    end
    _G["BuzzRoundFix_" .. name] = table.concat(plan, ",")
    install("register_plan")
    for i, entry in ipairs(entries) do AddGamePlanRounds(name, entry[1], i) end
    Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_" .. mode:upper(), name})
    for i, entry in ipairs(entries) do
        index, round = i, entry[1]
        local flags = entry[2]
        assert(BuzzRoundFix.currentSettings() == flags)
        local original = IncludeScript
        local path = GetRoundQuestionPlanScriptName()
        assert(limit == index)
        if not textOnly[round] and flags % 16 == 15 then
            assert(IncludeScript == original)
        else
            IncludeScript(path)
            assert(IncludeScript == original)
            local counts = {}
            for _, kind in ipairs(resources) do counts[kind] = (counts[kind] or 0) + 1 end
            for kind, bit in pairs(resourceBits) do
                assert((counts[kind] or 0) == (math.floor(flags / bit) % 2) * 8)
            end
        end
        local gradual = round == "PieFight" or round == "Eliminator"
        local style = AnswerBarSupport.PresentAnswers(0.5, gradual and "RevealText" or nil)
        assert(style == (flags >= 16 and "RevealText" or 0.5))
        AnswerBarSupport.WithdrawAnswers()
    end
end
index, round = 2, "PointBuilder"
Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", game})

local id, step, draws, resource = "6010300001", 1, 0, 0
function PrepareForAndStartGame() end
function PrepareForAndEndGame() end
function GetCurrentQuestionSpeechId() return id end
function GetRoundIterationNumber() return step end
function GetCachedQuestionResourceType() return resource end
function SetQuestionForCurrentIteration() assert(resource == 0) end
function SetQuestionIntoCacheForCurrentIteration()
    draws = draws + 1
    resource = draws == 1 and 2 or 0
    id = "6010300002"
end
install("questions")
install("questions")
PrepareForAndStartGame()
SetQuestionForCurrentIteration()
SetQuestionForCurrentIteration()
assert(draws == 0)
index = index + 1 -- same iteration number, next round
SetQuestionForCurrentIteration()
assert(draws == 2 and id == "6010300002")
step = 3
SetQuestionForCurrentIteration()
assert(draws == 14) -- exhausted pool
PrepareForAndEndGame()
PrepareForAndStartGame()
SetQuestionForCurrentIteration()
assert(draws == 14)
id = "6010300000"
for i = 4, 6 do step = i; SetQuestionForCurrentIteration() end
assert(draws == 14)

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
install("rounds")
install("rounds")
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
