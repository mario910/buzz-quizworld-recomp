-- Run from the repository root with Lua 5.1. Load the exact policies compiled into the port.
local file = assert(io.open("port/frontend_policy.cpp", "rb"))
local source = file:read("*a")
file:close()
local function install(name)
    local chunk = assert(source:match(name .. '_policy%[%]=R"lua%((.-)%)lua";'))
    assert(loadstring(chunk))()
end

local game, round, index = "p103PackGame4p", "PointBuilder", 0
BuzzRoundFix_p103PackGame4p = "PointBuilder=20,PieFight=1"
Menu = {Callbacks = {SetGameLaunch = function(_, params) return params[1] end}}
function GetCurrentRoundName() return round end
function GetCurrentRoundInGame() return index end
function GetRoundQuestionPlanScriptName() return "original" end
function IncludeScript() error("Expected custom question plan") end
local resources = {}
function CreateRoundQuestionPlan() resources = {} end
function AddRoundQuestionPlanOrder(_, op, kind)
    if op == "QUORDER_ADDPREFERREDRESOURCETYPE" then table.insert(resources, kind) end
end
function StoreRoundQuestionPlan() assert(#resources == 8) end
local completed = 0
AnswerBarSupport = {
    PresentAnswers = function(time, style) return style or time end,
    PauseAnswersTeletype = function() end,
    FinishAnswersTeletype = function() completed = completed + 1 end,
    WithdrawAnswers = function() end
}
install("rounds")
install("rounds")
assert(Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", "other"}) == "GAMEPLAN_PACK_4P")
assert(Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", game}) == "GAMEPLAN_DEFAULT")
local script = GetRoundQuestionPlanScriptName()
IncludeScript(script)
for _, kind in ipairs(resources) do assert(kind == 1) end
assert(AnswerBarSupport.PresentAnswers() == "RevealText")
AnswerBarSupport.WithdrawAnswers()
assert(completed == 1)
index, round = 1, "PieFight"
assert(AnswerBarSupport.PresentAnswers(10, "RevealText") == 0.5)

assert(Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", "p100PackGame4p"}) == "GAMEPLAN_PACK_4P")
BuzzRoundFix_p103PackGame4p = "PointBuilder=1,PointBuilder=4"
for base = 0, 1 do
    Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_4P", game})
    index, round = base, "PointBuilder"
    assert(BuzzRoundFix.currentSettings() == 1)
    index = base + 1
    assert(BuzzRoundFix.currentSettings() == 4)
end

local id, step, draws, resource = 10300001, 1, 0, 0
function PrepareForAndStartGame() end
function PrepareForAndEndGame() end
function GetCurrentQuestionSpeechId() return id end
function GetRoundIterationNumber() return step end
function GetCachedQuestionResourceType() return resource end
function SetQuestionForCurrentIteration() assert(resource == 0) end
function SetQuestionIntoCacheForCurrentIteration()
    draws = draws + 1
    resource = draws == 1 and 2 or 0
    id = 10300002
end
install("questions")
install("questions")
PrepareForAndStartGame()
SetQuestionForCurrentIteration()
SetQuestionForCurrentIteration()
assert(draws == 0)
index = index + 1 -- same iteration number, next round
SetQuestionForCurrentIteration()
assert(draws == 2 and id == 10300002)
step = 3
SetQuestionForCurrentIteration()
assert(draws == 14) -- exhausted pool
PrepareForAndEndGame()
PrepareForAndStartGame()
SetQuestionForCurrentIteration()
assert(draws == 14)
id = 10300000
for i = 4, 6 do step = i; SetQuestionForCurrentIteration() end
assert(draws == 14)
