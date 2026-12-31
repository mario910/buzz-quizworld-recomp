-- Run from the repository root with Lua 5.1. Load the exact policies compiled into the port.
local file = assert(io.open("port/frontend_policy.cpp", "rb"))
local source = file:read("*a"):gsub("\r\n","\n")
file:close()
local function install(name)
    local chunk = assert(source:match(name .. '_policy%[%]=R"lua%((.-)%)lua";'))
    -- This suite drives the online hooks. Join only the enabled C++ literals.
    if name == "rounds" then
        chunk = chunk:gsub('%)lua"\n#ifdef BUZZ_REVIVAL\nR"lua%(', '')
                     :gsub('%)lua"\n#else\nR"lua%(.-%)lua"\n#endif\nR"lua%(', '')
                     :gsub('%)lua"\n#endif\nR"lua%(', '')
    end
    assert(loadstring(chunk))()
end

do
    local online = 0
    function IncludeScript(op) assert(op == "@buzz/rpcn") return online end
    function DisplayNotSignedInScreen() error("Unexpected PSN prompt") end
    install("social")
    assert(DisplayNotSignedInScreen() == false)
    online = 1
    assert(DisplayNotSignedInScreen() == true)
    DisplayNotSignedInScreen, IncludeScript = nil, nil
    local waiting, calls = false, 0
    function IncludeScript(op)
        if op == "@buzz/rpcn" then return online end
        if op == "@buzz/social/open" then waiting = true end
        return waiting and 1 or 0
    end
    Menu = {OnlineSupport={ShouldProvideAccessToOnlineMenu=function(tag)
        assert(tag == 42)
        calls = calls + 1
        return true
    end}}
    install("social_menu")
    install("social_menu")
    local access = Menu.OnlineSupport.ShouldProvideAccessToOnlineMenu
    assert(access(42) and calls == 1)
    online = 0
    local pending = coroutine.wrap(access)
    pending(42)
    assert(waiting and calls == 1)
    waiting = false
    assert(pending() == false and calls == 1)
    pending = coroutine.wrap(access)
    pending(42)
    waiting, online = false, 1
    assert(pending() and calls == 2)
    Menu, IncludeScript = nil, nil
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
local collision,paired,retries=0,0,0
local rpcn, packDesign, selected = 0, 0, 0
local sofaSeed, sofaReady, preview, four = 0, false, false, false
function IncludeScript(path, flags, count)
    if path == "@buzz/packdesign" then return packDesign end
    if path == "@buzz/lobby/selected" then return selected end
    if path == "@buzz/rpcn" then return rpcn end
    if path == "@buzz/avatar" or path == "@buzz/avatar-modal" then return collision end
    if path == "@buzz/lobby/avatar" then return paired end
    if path == "@buzz/avatar-retry" then retries=retries+1; collision=2; return 8 end
    if path == "@buzz/sofa" then return sofaSeed end
    if path == "@buzz/sofa4" then return four and 1 or 0 end
    if path:match("^@buzz/sofaready/") then sofaReady = true; return end
    if path == "@buzz/online" then return sofaReady and 1 or 0 end
    if path == "@buzz/preview" then return sofaReady and preview and 1 or 0 end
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
local minimumPlayers
function AddRoundType(...)
    minimumPlayers = select(16, ...)
    return select(17, ...)
end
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

do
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
end

local online = {"GAMEPLAN_SOFA_SOFA", "NetworkGame"}
local standard = {"GAMEPLAN_STANDARD_4P", "ChannelHopperGame4p"}
local launch = Menu.Callbacks.SetGameLaunch
install("sofa")
assert(launch(nil, online) == online[1])
local order, override
function SetRoundMinimumPlayersOverride(n) override=n end
local function checkMinimum(kind, expected)
    AddRoundType(unpack({[2]=kind,[16]=3},1,17))
    assert(minimumPlayers==expected)
end
checkMinimum('BetIt',2)
rpcn=1
checkMinimum('BetIt',3)
checkMinimum('PieFight',2)
packDesign=1
function CreateGamePlanDesign(name)
    assert(name=='GAMEPLAN_BUZZ_PACK_SOFA')
    order={}
end
function AddGamePlanDesignChoice(choice) assert(choice=='SUBJECT') end
function AddGamePlanDesignRound(name, flags)
    assert(flags==(name=='FinalCountdown' and 3 or 0))
    table.insert(order,name)
end
function SaveGamePlanDesign()
    assert(override==2)
    assert(table.concat(order,',')=='PointBuilder,BoilingPoint,BetIt,TriggerFinger,FinalCountdown')
end
install('sofa')
function CreateGamePlanDesign(name) override=nil end
local running=true
ContestantSelection={HasLobbyCountdownStarted=function(text)
    if text then return text end
    return running
end}
function GetDataLocaleString() return 'POL' end
install('rounds')
install('rounds')
assert(ContestantSelection.HasLobbyCountdownStarted('timer')=='timer')
local notices=0
function GetTimeNow() return 0 end
function GetTimeDifferenceSecondsNow() return 1 end
MessageBoxMediator={IsMessageBoxOpen=function() return false end,
    ShowGenericMessageBox=function(_,_,_,_,body)
        assert(body:find('Zmień'))
        notices=notices+1
    end}
collision=1
for i=1,3 do assert(ContestantSelection.HasLobbyCountdownStarted('timer')=='timer') end
assert(notices==1)
collision=0
assert(ContestantSelection.HasLobbyCountdownStarted('timer')=='timer')
collision=1
ContestantSelection.HasLobbyCountdownStarted('timer')
ContestantSelection.HasLobbyCountdownStarted('timer')
assert(notices==2)
local banner
ContestantSelection.SetOnlineCSStateString=function(text) banner=text end
collision=2
ContestantSelection.HasLobbyCountdownStarted('timer')
assert(banner:find('zajęta') and notices==2)
local isHost=true
local locked,remaining,localStarts,broadcasts=false,5,0,0
Network={AmPeerToPeerHost=function() return isHost end,
    SendMessage=function(name,flag)
        assert(name=='DMEMessageTypeStartCountdown' and flag==false)
        broadcasts=broadcasts+1
    end}
ContestantSelection.StartCountdown=function() localStarts=localStarts+1 end
ContestantSelection.IsGameLocked=function() return locked end
ContestantSelection.GetLobbyCounter=function() return remaining end
collision=4
for _,state in ipairs({{false,true,5},{true,false,5},{true,true,0},{true,true,21}}) do
    running,locked,remaining=state[1],not state[2],state[3]
    assert(ContestantSelection.HasLobbyCountdownStarted()==running)
    assert(localStarts==0 and broadcasts==0)
end
remaining=5
ContestantSelection.HasLobbyCountdownStarted('timer')
assert(retries==0 and localStarts==1 and broadcasts==1)
paired=1
for i=1,3 do ContestantSelection.HasLobbyCountdownStarted('timer') end
assert(retries==0 and notices==2)
collision=0
ContestantSelection.HasLobbyCountdownStarted('timer')
collision=4
isHost=false
ContestantSelection.HasLobbyCountdownStarted('timer')
assert(retries==1)
isHost=true
collision,paired=4,2
ContestantSelection.HasLobbyCountdownStarted('timer')
assert(retries==2 and notices==2 and localStarts==1 and broadcasts==1)
-- A fresh lobby has a separate allowance. The guest cannot spend it.
running,collision=false,0
ContestantSelection.HasLobbyCountdownStarted()
running,isHost,collision=true,false,4
ContestantSelection.HasLobbyCountdownStarted()
assert(localStarts==1 and broadcasts==1)
isHost,collision,remaining=true,4,20
ContestantSelection.HasLobbyCountdownStarted()
assert(localStarts==2 and broadcasts==2)
Network=nil
collision=0
MessageBoxMediator=nil
ContestantSelection=nil
GetDataLocaleString=nil
CreateGamePlanDesign('GAMEPLAN_STANDARD_4P')
assert(override==2)
CreateGamePlanDesign('GAMEPLAN_PACK_8P')
assert(override==2)
CreateGamePlanDesign('GAMEPLAN_SOFA_SOFA')
assert(override==nil)
CreateGamePlanDesign('GAMEPLAN_MEMORYLOG_1P')
assert(override==nil)
assert(launch(nil,online)==online[1])
selected=1
assert(launch(nil,online)=='GAMEPLAN_BUZZ_PACK_SOFA' and online[1]=='GAMEPLAN_SOFA_SOFA')
assert(launch(nil,standard)==standard[1])
selected,packDesign,rpcn=0,0,0
function CreateGamePlanDesign(name) assert(name == "GAMEPLAN_BUZZ_SOFA"); order = {} end
function AddGamePlanDesignChoice(choice) assert(choice == "SUBJECT") end
function AddGamePlanDesignRound(name, flags)
    assert(flags == 0)
    for _, old in ipairs(order) do assert(old ~= name) end
    table.insert(order, name)
end
function SaveGamePlanDesign() assert(#order == 5 and order[5] == "BetIt") end
for _, small in ipairs({false,true}) do
    four = small
    local variants, pie = {}, false
    for code=1,128 do
        sofaSeed = code
        install("sofa")
        local key = table.concat(order, "/")
        variants[key] = true
        if key:find("PieFight") then pie = true end
        install("sofa")
        assert(key == table.concat(order, "/"))
    end
    assert(next(variants,next(variants)) and pie == small)
end
assert(launch(nil, online) == "GAMEPLAN_BUZZ_SOFA" and online[1] == "GAMEPLAN_SOFA_SOFA")
assert(launch(nil, standard) == "GAMEPLAN_STANDARD_4P")
preview = true
assert(launch(nil, standard) == "GAMEPLAN_BUZZ_SOFA")
assert(launch(nil, {"GAMEPLAN_SOFA_SOFA","UCQGame4p"}) == "GAMEPLAN_SOFA_SOFA")

-- Only the agreed pair may request a custom network round.
BuzzPairedPacks = {seen={}, packs={{"POL",103},{"POL",105}}, me="one"}
local names = {"Two","ONE"}
Network = {
    GetClientCountInGame = function() return #names end,
    GetClientNameInGame = function(i) return names[i] end,
}
local registered, choice, stock = {}, nil, 0
function IncludeScript(msg)
    if msg=="@buzz/self/one" then return 1 end
    local step = string.match(msg,"^@buzz/lobby/slot/(%d)/two$")
    if step then return tonumber(step)%2==1 and 103 or 105 end
    return 0
end
function AmDoingSofaVsSofaGame() return true end
function AddRoundNew(id, plan, _, kind, _, dir)
    if plan == "NetworkGame" then
        assert(not registered[id])
        registered[id] = dir .. "/" .. kind
    end
end
function AddRoundChoice(id) choice = registered[tonumber(id)] end
function GetNumberOfRoundChoicesAvailable() return choice and 1 or 0 end
function ProcessSelectedRounds() stock = stock + 1 end
function GetNextRoundName() return "" end
install("paired")
install("paired")
for _,id in ipairs({105,101,103,103}) do
    AddRoundNew(0,"p"..id.."PackGame4p",0,"PointBuilder",0,string.format("PACK%04d",id),"test")
end
for i,kind in ipairs({"PointBuilder","BoilingPoint","BetIt","TriggerFinger","FinalCountdown"}) do
    index = i - 1
    ProcessSelectedRounds()
    assert(choice == (i%2 == 1 and "PACK0103/" or "PACK0105/") .. kind)
end
assert(stock == 0)
-- A later login supersedes the placeholder used to build the boot script.
BuzzPairedPacks.dynamic, BuzzPairedPacks.me = true, "ps3player"
choice, index = nil, 0
ProcessSelectedRounds()
assert(choice == "PACK0103/PointBuilder" and stock == 0)
BuzzPairedPacks.dynamic, BuzzPairedPacks.me = false, "one"
-- A remote winner may leave the client waiting for a sixth round.
-- Only the agreed pair's RoundEnd may resolve that decision.
do
    local savedRound=round
    local nativeCalls=0
    function IsGameOver() nativeCalls=nativeCalls+1;return false end
    round="FinalCountdown"
    install("paired")
    assert(not IsGameOver()) -- gameplay, outside RoundEnd
    EndOfRound={DoEndLastRound=function() end}
    names[1]="unknown"
    install("paired")
    assert(not IsGameOver()) -- no agreement
    names[1]="two"
    round="TriggerFinger"
    install("paired")
    assert(not IsGameOver()) -- before the final
    round="finalcountdown"
    install("paired")
    install("paired")
    assert(IsGameOver() and nativeCalls==4)
    round=savedRound
    EndOfRound,IsGameOver,BuzzPairedPacks.ending=nil,nil,nil
end
names[1] = "unknown"
ProcessSelectedRounds()
names = {"two","one","third"}
ProcessSelectedRounds()
assert(stock == 2)

-- A changing inventory must not add a row per pack to the online menu.
local function newMenu()
    return {
        rows={},
        Initialise=function() end,
        AddMenuItem=function(self,item) table.insert(self.rows,item) end,
    }
end
Menu_Instance = {New=newMenu, AddMenuItem=function(self,item) table.insert(self.rows,item) end}
local slots = {117,208,309}
function GetDataLocaleString() return "POL" end
function GetPackInfo4PlayerGameName(id) return "p"..slots[id].."PackGame4p" end
function GetPackInfoMenuNameKey(id) return "title"..id end
function GetPackInfoDescriptionKey(id) return "description"..id end
function IsPackAtIndexEnabled(nth) return nth~=3 end
local selected,restoreDesign
function IncludeScript(msg)
    if msg=='@buzz/lobby/restore-design' then return restoreDesign and 1 or 0 end
    if msg=='@buzz/lobby/restored' then restoreDesign=false end
    if msg:find("^@buzz/lobby/mode/") then selected=msg end
    return 0
end
Menu = {Type={_Text=1}, RAWSTRING="raw", NAMEDTEXT="key", Callbacks={StartSofaVsSofa=function() end},
    PackManagement={GetListOfDownloadedPacks=function()
        return {{id=1,nth=1},{id=2,nth=2},{id=3,nth=3}}
    end}, Online={BuildMenu=function()
        local main=newMenu()
        Menu_Instance.AddMenuItem(newMenu(),{_ActivationCallback=Menu.Callbacks.StartSofaVsSofa})
        Menu_Instance.AddMenuItem(main,{_TitleString={"key","MainMenu_Online_NormalGame_Title"}})
        return main
    end}}
BuzzPairedPacks={seen={},packs={{"POL",117},{"POL",208},{"POL",309}},me="one"}
install("paired")
local rows=Menu.Online.BuildMenu().rows
assert(#rows==3 and rows[2]._TitleString[2]=="Wspólne paczki")
assert(rows[3]._TitleString[2]=="Wybierz paczkę")
local options=rows[3]._StaticSubMenu.rows
assert(#options==2 and options[2]._TitleString[1]=="key" and options[2]._TitleString[2]=="title2")
assert(options[2]._TooltipString[2]=="description2")
options[2]._StaticSubMenu.rows[1]._ActivationCallback()
assert(selected=="@buzz/lobby/mode/POL/208,117,208")
rows[2]._StaticSubMenu.rows[1]._ActivationCallback()
assert(selected=="@buzz/lobby/mode/POL/0,117,208")
-- A guest can wait for an invitation without starting a public search.
local normalBuild = Menu.Online.BuildMenu
local privateCount = newMenu()
Menu.Online.BuildMenu=function()
    local main=newMenu()
    Menu_Instance.AddMenuItem(newMenu(),{_ActivationCallback=Menu.Callbacks.StartSofaVsSofa})
    Menu_Instance.AddMenuItem(main,{_TitleString={"key","MainMenu_Online_NormalGame_Title"}})
    Menu_Instance.AddMenuItem(main,{_TitleString={"key","MainMenu_Online_CustomGame_Title"},
        _StaticSubMenu=privateCount})
    return main
end
install("paired")
local privateOptions=Menu.Online.BuildMenu().rows[4]._StaticSubMenu.rows
assert(privateOptions[2]._Precondition() and selected=="@buzz/lobby/mode/POL/208,117,208")
local routes=privateOptions[2]._StaticSubMenu.rows
assert(#routes==2 and routes[2]._StaticSubMenu==privateCount)
routes[1]._BackCallback()
assert(selected=="@buzz/lobby/mode/")
Menu.Online.BuildMenu=normalBuild
BuzzPairedPacks.packs={{"ITA",117}}
assert(#Menu.Online.BuildMenu().rows==1)

local voted
local refresh, started, locked, status = 0, false, false, 18
local checks=0
Network.IsBuddyGame=function() return true end
names={"one","two"}
function IncludeScript(msg)
    if msg=="@buzz/lobby/candidate/1" then return 107 end
    if msg:find("^@buzz/lobby/vote/") then voted=msg end
    if msg=="@buzz/lobby/selected" then return 1 end
    if msg=="@buzz/lobby/peer/two" then checks=checks+1;return status end
    if msg=="@buzz/lobby/stock/two" then status=0 return 1 end
    return 0
end
ContestantSelection={
    HasLobbyCountdownStarted=function() return started end,
    IsGameLocked=function() return locked end,
    StartCountdown=function() refresh=refresh+1 end,
}
install("paired")
assert(not ContestantSelection.HasLobbyCountdownStarted() and refresh==0 and checks==0)
started=true
assert(ContestantSelection.HasLobbyCountdownStarted() and refresh==1 and checks==1)
Network.IsBuddyGame=nil
locked=true
ContestantSelection.HasLobbyCountdownStarted()
locked=false
status=1
ContestantSelection.HasLobbyCountdownStarted()
status=0
ContestantSelection.HasLobbyCountdownStarted()
assert(refresh==1)

-- A single candidate must leave no gap in the native button list.
local now,buttons,open,joined = 0,nil,false,0
function GetTimeNow() return now end
function GetTimeDifferenceSecondsNow(t) return now-t end
ContestantSelection.GetNumberLocalParticipants=function() return joined end
Text={GetTextFromNamedString=function() return "QA" end}
MessageBoxMediator={
    IsMessageBoxOpen=function() return open end,
    ShowGenericMessageBox=function(...) buttons={...};open=true end,
    GetButtonPress=function() return 1 end,
}
status=23
local tick=ContestantSelection.HasLobbyCountdownStarted
tick()
joined=1
tick()
assert(not open and not voted)
now=2
tick()
assert(open and buttons[7] and buttons[9] and buttons[11] and not buttons[13])
open=false
tick()
assert(voted=="@buzz/lobby/vote/0")

-- A client outside the pack protocol has no vote. Never assume consent.
status=28
local oldRefresh=refresh
joined=0
tick()
now=25
joined=1
tick()
assert(not open and status==28)
now=26
tick()
assert(open and buttons[5]:find("Rywal") and buttons[7] and buttons[9] and not buttons[11])
assert(refresh==oldRefresh and status==28)
local restored=false
function FlushGamePlanDesign(name) assert(name=='GAMEPLAN_BUZZ_PACK_SOFA') order={} end
function AddGamePlanDesignRound(name) table.insert(order,name) end
function SaveGamePlanDesign() restored=override==0 and #order==5 end
MessageBoxMediator.GetButtonPress=function() return 0 end
open=false
tick()
assert(not restored and status==28)
tick()
now=27
tick()
assert(open)
open=false
now=28
tick()
assert(restored and status==0)
restoreDesign=true
rows[2]._StaticSubMenu.rows[1]._ActivationCallback()
assert(not restoreDesign and override==2 and #order==5)

-- A pack guest must wait for the world and install the route before joining.
local role, world, assigned, joins, routes, icon = 2, 0, nil, 0, 0, false
function IncludeScript(msg)
    if msg=="@buzz/lobby/rematch/one" then return role end
    if msg=="@buzz/lobby/world" then return world end
    if msg=="@buzz/rematch-route" then
        assert(assigned==world)
        routes=routes+1
        return 1
    end
    return 0
end
function ActivateInGameDownloadingIcon() icon=true end
function DeactivateInGameDownloadingIcon() icon=false end
Network.SetRematchGameId=function(id) assigned=id end
Network.GetRematchGameId=function() return assigned end
Network.JoinRematchGame=function() joins=joins+1 return true end
install("paired")
install("paired")
local guest=coroutine.wrap(Network.JoinRematchGame)
guest()
guest()
assert(icon and joins==0 and routes==0)
world=518
assert(guest() and not icon and joins==1 and routes==1 and assigned==518)
world=16777216
local expired=coroutine.wrap(Network.JoinRematchGame)
expired()
assert(expired()==false and not icon and joins==1)
for _,r in ipairs({1,0}) do
    role=r
    assert(Network.JoinRematchGame() and routes==1)
end
assert(joins==3)
role,world=2,16777218
local host=coroutine.wrap(Network.JoinRematchGame)
host()
assert(host() and not icon and joins==4 and routes==1)
