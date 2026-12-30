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
local narrated, reads = {}, 0
function IncludeScript(path, flags, count)
    if path == "@buzz/narrator" then return 1 end
    if path:match("^@buzz/silent/") then return path == "@buzz/silent/6010400015" and 1 or 0 end
    if path == "@buzz/narrate" then table.insert(narrated,flags) return end
    if path == "@buzz/read" then reads = reads + 1 return end
    if path == "@buzz/trace" then return 0 end
    local action, key = path:match("^@buzz/(%a+)/?(.*)$")
    if action == "add" then plans[key] = {flags, count}
    elseif action == "start" then active, asked = key, {}
    elseif action == "gameplay" then studio_players = flags
    elseif action == "reset" then asked = {}
    elseif action == "round" then return unpack(plans[active .. "/" .. key] or {0, 0})
    elseif action == "plays" then return asked[key] or 0
    elseif action == "pick" then asked[key] = (asked[key] or 0)+1
    elseif action == "minimum" then
        if key == 'p103_music/0' then
            return math.min(asked["6010300001"] or 0, asked["6010300002"] or 0), 2
        end
        return 0, 0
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
local wide = Menu.Home.GetPackList("p103QtvWideGame4p")
assert(wide._DynamicSubMenu == Menu.Home.BuildMenu)
assert(wide._ActivationParam[4] == "p103QtvWideGame8p")
assert(Menu.Home.GetPackList("p103QtvPackGame4p")._DynamicSubMenu == nil)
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

function GetCurrentRoundPackageInfo() return "p103_music" end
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
ContestantSelection = {
    GetNumberOfCompletedParticipants = function() return 4 end,
    IsParticipantActive = function(slot) return slot == 1 or slot == 4 end,
}
PrepareForAndStartGame()
assert(studio_players == 2)
ContestantSelection.GetNumberOfCompletedParticipants = function() return 8 end
ContestantSelection.IsParticipantActive = function() return true end
PrepareForAndStartGame()
assert(studio_players == 8)
ContestantSelection = nil
SetQuestionForCurrentIteration()
SetQuestionForCurrentIteration()
assert(draws == 0)
index = index + 1 -- same iteration number, next round
SetQuestionForCurrentIteration()
assert(draws == 2 and id == "6010300002")
step = 3
SetQuestionForCurrentIteration()
assert(draws == 2 and asked[id] == 2) -- both exhausted, second pass starts
PrepareForAndEndGame()
PrepareForAndStartGame()
SetQuestionForCurrentIteration()
assert(draws == 2)
id = "6010300000"
Text = {DEBUGGetQuestionText=function() return "Które miasto?" end}
QuestionTabSupport = {
    PrepareQuestionTabWithNamedText=function(name) return name end,
    PresentQuestion=function(a,b) return b,a end,
    WithdrawQuestion=function(duration) return duration end
}
for i = 4, 6 do step = i; SetQuestionForCurrentIteration() end
assert(draws == 2)
assert(narrated[#narrated]=="Które miasto?" and reads==0)
local before = #narrated
SetQuestionForCurrentIteration()
assert(#narrated==before)
assert(QuestionTabSupport.PrepareQuestionTabWithNamedText("BetItBettingPrompt")=="BetItBettingPrompt")
assert(QuestionTabSupport.WithdrawQuestion(.2)==.2)
assert(#narrated==before and reads==0)
local a,b = QuestionTabSupport.PresentQuestion(2,3)
assert(a==3 and b==2 and reads==1)
assert(QuestionTabSupport.WithdrawQuestion(.5)==.5 and narrated[#narrated]=="")
id = "6010400002"
SetQuestionForCurrentIteration()
assert(narrated[#narrated]=="")
id = "6010400015"
SetQuestionForCurrentIteration()
assert(narrated[#narrated]=="Które miasto?")

-- UCQ and Sofa questions must not be re-drawn, even with repeated speech IDs.
local savedDraws = draws
function AmDoingAnyKindOfUCQGame() return true end
id = "INVALID_SPEECHID"
Text.DEBUGGetQuestionText = function() return "MyBuzz?" end
step = step + 1
SetQuestionForCurrentIteration()
assert(narrated[#narrated] == "MyBuzz?")
AmDoingAnyKindOfUCQGame = nil
function AmDoingSofaVsSofaGame() return true end
id = "6010400002"
for i=1,3 do step = step + 1; SetQuestionForCurrentIteration() end
assert(draws == savedDraws and narrated[#narrated] == "")

-- A mixed design carries its history into a new round VM. Do not count
-- the cache placeholder of a custom card, or accept a run of 12 duplicates.
AmDoingSofaVsSofaGame = nil
Menu.Callbacks.SetGameLaunch(nil, {"GAMEPLAN_PACK_8P", "p103QtvWideGame8p"})
assert(active == 'p103qtvwidegame8p')
BuzzNoRepeat.customDeck = true
id = "6010300002"
SetQuestionForCurrentIteration()
assert(not asked[id])
BuzzNoRepeat.customDeck = nil
BuzzNoRepeat.pick("6010300001")
BuzzNoRepeat = nil
id,draws = "6010300001",0
function SetQuestionForCurrentIteration() end
function SetQuestionIntoCacheForCurrentIteration()
    draws = draws+1
    if draws == 25 then id = "6010300002" end
end
install("questions")
SetQuestionForCurrentIteration()
assert(draws==25 and asked[id]==1)
step = step+1
SetQuestionForCurrentIteration()
assert(asked[id]==2 and draws==25)
step = step+1
function SetQuestionForCurrentIteration() end
function SetQuestionIntoCacheForCurrentIteration() id = "6010300001" end
install("questions")
SetQuestionForCurrentIteration()
assert(id=="6010300001" and asked[id]==2)
