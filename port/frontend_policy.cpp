// Game-specific frontend policy applied to the original scripts at runtime.
#include "ppu_recomp.h"
#include "frontend_policy.h"
#include "../ps3recomp/runtime/memory/vm.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>
#include <string>

extern "C" {
void ppu_register_function(uint64_t,void(*)(ppu_context*));
extern vm_stack_alloc g_vm_stack_alloc;
extern PPU_THREAD_LOCAL ppu_context* g_active_ctx;
extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
}
namespace {
bool offline=false,hide_store=false;
uint32_t script_memory=0;
constexpr char store_policy[]=
    "assert(Menu and Menu.Callbacks, 'Buzz port: missing menu callbacks')\n"
    "Menu.Callbacks.ShouldAllowAccessToDLC = function() return false end\n";

// The two-set warning replaces the body text when the second receiver appears.
// Reuse both localized strings at that transition and leave device mapping to Lua.
constexpr char buzzer_test_policy[]=R"lua(
local tester = assert(BuzzerTester, 'Buzz port: missing buzzer tester')
if tester.buzzPortExitHintInstalled then return end
local check = assert(tester.CheckForBuzzerMovement)
tester.CheckForBuzzerMovement = function()
    local previous = tester.NumBuzzersInserted
    local ready = check()
    if previous < 2 and tester.NumBuzzersInserted >= 2 then
        local warning = Text.GetTextFromNamedString('MainMenu_BuzzerTest_TooManyBuzzers')
        local exitHint = Text.GetTextFromNamedString('MainMenu_BuzzerTest_Instructions')
        Text.SetTextString(warning .. '\n' .. exitHint, tester.buzzTestBodyHandle)
    end
    return ready
end
tester.buzzPortExitHintInstalled = true
)lua";

// Adapted from eftsev/BuzzQWMods (MIT, see THIRD_PARTY_NOTICES.md).
constexpr char rounds_policy[]=R"lua(
if type(BuzzRoundFix) == 'table' then return BuzzRoundFix.install() end
local M = {}
BuzzRoundFix = M

local TEXT, PICTURE, MUSIC, VIDEO, GRADUAL = 1, 2, 4, 8, 16
local KINDS = TEXT + PICTURE + MUSIC + VIDEO
-- The game's own settings (roundtypes.clu), by AddRoundType argument 2, lowercased.
local textOnly = {passthebomb = true, piefight = true, finalcountdown = true, eliminator = true,
                  onthespot = true, boilingpoint = true}
local gradualRounds = {piefight = true, eliminator = true}

local function has(flags, flag) return ((flags - flags % flag) / flag) % 2 == 1 end
local function lower(name)
    if type(name) ~= 'string' then return '' end
    return string.lower(name)
end
local function defaults(round)
    return (textOnly[round] and TEXT or KINDS) + (gradualRounds[round] and GRADUAL or 0)
end
local function currentRound()
    if type(GetCurrentRoundName) ~= 'function' then return '' end
    return lower(GetCurrentRoundName())
end

-- The pack game being played (from its launch), and its rounds' settings.
M.parsed = {}
local function rounds(game)
    if type(game) ~= 'string' or type(_G) ~= 'table' then return nil end
    local data = _G['BuzzRoundFix_' .. game]
    if type(data) ~= 'string' then return nil end
    local cached = M.parsed[game]
    if cached and cached.data == data then return cached.list end
    local list, from = {}, 1
    while from <= string.len(data) do
        local stop = string.find(data, ',', from, true) or (string.len(data) + 1)
        local item = string.sub(data, from, stop - 1)
        local eq = string.find(item, '=', 1, true)
        if eq then
            local flags = tonumber(string.sub(item, eq + 1))
            if flags then table.insert(list, {type = lower(string.sub(item, 1, eq - 1)), flags = flags}) end
        end
        from = stop + 1
    end
    M.parsed[game] = {data = data, list = list}
    return list
end
-- Registration, menu and gameplay can run in separate Lua environments.
-- The port consumes @buzz/ messages locally, before file resolution.
local bridge = IncludeScript
local tracing = bridge('@buzz/trace') == 1
local function registerPlan()
    local add = AddGamePlanRounds
    if type(add) ~= 'function' then return end
    if add == M.add then add = M.original end
    M.original = add
    local positions = {}
    M.add = function(game, kind, count, ...)
        if type(game) == 'string' and string.find(game, '^p%d+PackGame[48]p$') then
            local index = (positions[game] or 0) + 1
            positions[game] = index
            local list = rounds(game)
            local entry = list and list[index]
            local flags = entry and entry.type == lower(kind) and entry.flags or defaults(lower(kind))
            bridge('@buzz/add/' .. lower(game) .. '/' .. index .. '/' .. lower(kind), flags, count or 0)
        end
        return add(game, kind, count, ...)
    end
    AddGamePlanRounds = M.add
end
M.registerPlan = registerPlan
M.currentSettings = function()
    local round = currentRound()
    if round == '' or type(GetCurrentRoundInGame) ~= 'function' then return nil, round end
    local index = GetCurrentRoundInGame()
    if type(index) ~= 'number' then return nil, round end
    local flags, count = bridge('@buzz/round/' .. index .. '/' .. round, 0)
    if flags and flags > 0 then return flags, round, count end
    return nil, round
end

-- Custom packs normally launch the four-player plan directly. Reuse the
-- home menu's player selector and its check for a second receiver.
local function installPackSelector()
    local home = type(Menu) == 'table' and Menu.Home
    local list = type(home) == 'table' and home.GetPackList
    if type(list) ~= 'function' or list == M.list then return end
    local function prepare(item)
        local params = type(item) == 'table' and item._ActivationParam
        if type(params) == 'table' and params[1] == 'GAMEPLAN_PACK_4P'
           and type(params[2]) == 'string' and item._DynamicSubMenu == nil then
            local _, _, id = string.find(params[2], '^p(%d+)PackGame4p$')
            if id and tonumber(id) >= 101 and type(home.BuildMenu) == 'function'
               and type(home.SetGameLaunchParams) == 'function' then
                item._ActivationCallback = home.SetGameLaunchParams
                item._ActivationParam = {params[1], params[2], 'GAMEPLAN_PACK_8P', 'p' .. id .. 'PackGame8p'}
                item._DynamicSubMenu = home.BuildMenu
            end
        end
    end
    M.list = function(...)
        local class = Menu_Instance
        local add = type(class) == 'table' and class.AddMenuItem
        if type(add) ~= 'function' then return list(...) end
        class.AddMenuItem = function(self, item, ...)
            prepare(item)
            return add(self, item, ...)
        end
        local ok, a, b, c = pcall(list, ...)
        class.AddMenuItem = add
        if not ok then error(a) end
        return a, b, c
    end
    home.GetPackList = M.list
end

local function installPackGamePlan()
    if type(Menu) ~= 'table' or type(Menu.Callbacks) ~= 'table' then return end
    local callbacks = Menu.Callbacks
    local launch = callbacks.SetGameLaunch
    -- Already ours, or the menu callbacks were loaded again (then wrap the new one).
    if type(launch) ~= 'function' or launch == M.launch then return end
    M.launch = function(context, params, flag)
        local game = ""
        local name = type(params) == 'table' and params[2]
        local first, last, number
        if type(name) == 'string' then first, last, number = string.find(name, '^p(%d+)PackGame') end
        if number and tonumber(number) >= 101 then
            game = lower(name)
            if params[1] == 'GAMEPLAN_PACK_4P' or params[1] == 'GAMEPLAN_PACK_8P' then
                params = {'GAMEPLAN_DEFAULT', params[2], params[3]}
            end
        end
        bridge("@buzz/start/" .. game)
        return launch(context, params, flag)
    end
    callbacks.SetGameLaunch = M.launch
end

local function installRoundTypes()
    local addRoundType = AddRoundType
    if type(addRoundType) ~= 'function' or addRoundType == M.addRoundType then return end
    M.addRoundType = function(a1, roundName, a3, a4, a5, questionPlan, a7, a8, a9, a10,
                              a11, a12, a13, a14, a15, minPlayers, textFlag, a18, a19, a20, ...)
        if type(minPlayers) == 'number' and minPlayers > 2 then minPlayers = 2 end
        if textOnly[lower(roundName)] and textFlag == 1 then textFlag = 0 end
        return addRoundType(a1, roundName, a3, a4, a5, questionPlan, a7, a8, a9, a10,
                            a11, a12, a13, a14, a15, minPlayers, textFlag, a18, a19, a20, ...)
    end
    AddRoundType = M.addRoundType
end

-- Resource types: 0 text, 1 music, 2 video, 3 picture (RoundPlanPreferAssets order).
local preferences = {
    {2, 3, 0, 1}, {3, 1, 2, 0}, {3, 0, 2, 1}, {0, 2, 3, 1},
    {3, 2, 1, 0}, {1, 3, 0, 2}, {0, 3, 2, 1}, {3, 0, 2, 1},
}
local resourceFlag = {[0] = TEXT, [1] = MUSIC, [2] = VIDEO, [3] = PICTURE}
local function storePlan(flags)
    CreateRoundQuestionPlan()
    for i, order in ipairs(preferences) do
        local step = i - 1
        AddRoundQuestionPlanOrder(step, 'QUORDER_CLEARPREFERREDRESOURCETYPE', 0, 0)
        for _, resourceType in ipairs(order) do
            if has(flags, resourceFlag[resourceType]) then
                AddRoundQuestionPlanOrder(step, 'QUORDER_ADDPREFERREDRESOURCETYPE', resourceType, 0)
            end
        end
        AddRoundQuestionPlanOrder(step, 'QUORDER_QUESTIONBYPREFERREDRESOURCETYPE', 0, 0)
    end
    AddRoundQuestionPlanOrder(table.getn(preferences), 'QUORDER_JUMPTOSTEP', 0, 0)
    StoreRoundQuestionPlan()
end

local function installQuestionPlans()
    local planName = GetRoundQuestionPlanScriptName
    if type(planName) ~= 'function' or planName == M.planName then return end
    if type(CreateRoundQuestionPlan) ~= 'function' or type(AddRoundQuestionPlanOrder) ~= 'function'
       or type(StoreRoundQuestionPlan) ~= 'function' then return end
    M.planName = function(...)
        local name = planName(...)
        local flags, round, count = M.currentSettings()
        if count and count > 0 and type(SetNumberOfRoundIterations) == 'function' then
            SetNumberOfRoundIterations(count)
        end
        -- AddRoundType removed the global text restriction, including for non-pack games.
        if textOnly[round] and not flags then flags = defaults(round) end
        if flags and (textOnly[round] or flags % GRADUAL ~= KINDS) and type(IncludeScript) == 'function' then
            -- Replace only the next include, of this plan, with the stored plan.
            local includeScript = IncludeScript
            IncludeScript = function(script, ...)
                IncludeScript = includeScript
                if script == name then
                    if tracing then bridge('@buzz/log/plan/' .. round .. '/' .. flags) end
                    return storePlan(flags)
                end
                return includeScript(script, ...)
            end
        end
        return name
    end
    GetRoundQuestionPlanScriptName = M.planName
end

local function installAnswerBars()
    local bars = AnswerBarSupport
    if type(bars) ~= 'table' or bars.buzzRoundFixHooked then return end
    local present, pause, finish = bars.PresentAnswers, bars.PauseAnswersTeletype, bars.FinishAnswersTeletype
    if type(present) ~= 'function' or type(pause) ~= 'function' or type(finish) ~= 'function' then return end
    local revealing = false
    local function completeReveal()
        if revealing then
            revealing = false
            pause()
            finish()
        end
    end
    bars.PresentAnswers = function(time, style, ...)
        completeReveal()
        local flags, round = M.currentSettings()
        local function show(duration, mode, ...)
            if tracing then bridge('@buzz/log/answers/' .. round .. '/' .. tostring(mode)) end
            return present(duration, mode, ...)
        end
        if flags then
            local gradual = has(flags, GRADUAL)
            if gradual ~= (gradualRounds[round] == true) then
                if gradual and style == nil then
                    revealing = true
                    return show(10, 'RevealText', ...)
                elseif not gradual and style == 'RevealText' then
                    return show(0.5, nil, ...)
                end
            end
        end
        return show(time, style, ...)
    end
    for _, name in ipairs({'ShowIncorrectAnswers', 'ObscureIncorrectAnswers', 'WithdrawAnswers',
                           'WithdrawUnShuffledAnswers', 'UnshuffleAnswers'}) do
        local original = bars[name]
        if type(original) == 'function' then
            bars[name] = function(...)
                completeReveal()
                return original(...)
            end
        end
    end
    bars.buzzRoundFixHooked = true
end

-- Pie Fight uses the Over the Edge awards (BuzzQWMods 8-Player Rounds 0.16).
local piePoints = {
    [2] = {1000, 0},
    [3] = {1000, 500, 0},
    [4] = {1000, 500, 250, 0},
    [5] = {1000, 750, 500, 250, 0},
    [6] = {1000, 800, 600, 400, 200, 0},
    [7] = {1000, 830, 660, 490, 330, 160, 0},
    [8] = {1000, 840, 720, 580, 440, 300, 160, 0},
}
local pie
local function startPie()
    pie = nil
    if type(GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers) ~= 'function'
       or type(GetContestantTotalPointsForGame) ~= 'function'
       or type(SetContestantIterationScore) ~= 'function'
       or type(GetContestantNumberOfLives) ~= 'function' then return end
    local n = GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()
    if not piePoints[n] then return end
    local start = {}
    for c = 1, n do
        start[c] = tonumber(GetContestantTotalPointsForGame(c))
        if not start[c] then return end
    end
    pie = {n = n, start = start, rank = {}, throws = 0}
end
local function trackPie()
    if not pie then return end
    pie.throws = pie.throws + 1
    for c = 1, pie.n do
        -- Knockouts keep their throw number. Survivors always rank above it.
        if not pie.rank[c] or pie.rank[c] >= pie.throws then
            local lives = tonumber(GetContestantNumberOfLives(c))
            if not lives then pie = nil; return end
            if lives <= 0 or (HasContestantLeftGame and HasContestantLeftGame(c)) then
                pie.rank[c] = pie.throws
            else
                pie.rank[c] = pie.throws + lives
            end
        end
    end
end
local function awardPie()
    trackPie()
    if not pie then return end
    local state, given = pie, {}
    pie = nil
    for c = 1, state.n do
        local total = tonumber(GetContestantTotalPointsForGame(c))
        if not total then return end
        given[c] = total - state.start[c]
    end
    for c = 1, state.n do
        local place = 1
        for d = 1, state.n do
            if state.rank[d] > state.rank[c] then place = place + 1 end
        end
        local points = piePoints[state.n][place]
        -- Each call adds to the total and replaces the score shown on the panel.
        SetContestantIterationScore(c, -given[c])
        SetContestantIterationScore(c, points)
        if points > 0 and SetContestantAnswered then SetContestantAnswered(c)
        elseif points == 0 and ClearContestantAnsweredState then ClearContestantAnsweredState(c) end
        if tracing then bridge('@buzz/log/pie/' .. c .. '/' .. place .. '/' .. points) end
    end
    if CalculatePositions then CalculatePositions() end
end
local function installPie()
    local allocate, throw, tidy = AllocatePies, DoPieFightInterface, TidyUpAtEndOfPieFight
    if type(allocate) == 'function' and allocate ~= M.allocate then
        M.allocate = function(...)
            startPie()
            return allocate(...)
        end
        AllocatePies = M.allocate
    end
    if type(throw) == 'function' and throw ~= M.throw then
        M.throw = function(...)
            local a, b, c = throw(...)
            trackPie()
            return a, b, c
        end
        DoPieFightInterface = M.throw
    end
    if type(tidy) == 'function' and tidy ~= M.tidy then
        M.tidy = function(...)
            local ui = UI_AvatarInterface
            local show = ui and ui.ShowScoresGainedSequential
            if not pie or type(show) ~= 'function' then pie = nil; return tidy(...) end
            local function display(...)
                awardPie()
                return show(...)
            end
            ui.ShowScoresGainedSequential = display
            tidy(...)
            if ui.ShowScoresGainedSequential == display then ui.ShowScoresGainedSequential = show end
            pie = nil
        end
        TidyUpAtEndOfPieFight = M.tidy
    end
end

function M.install()
    installPie()
    installPackSelector()
    installPackGamePlan()
    installRoundTypes()
    installQuestionPlans()
    installAnswerBars()
end
M.install()
)lua";

constexpr char questions_policy[]=R"lua(
if type(BuzzNoRepeat) == 'table' then return BuzzNoRepeat.install() end
local M = {}
local bridge = IncludeScript
BuzzNoRepeat = M
local tracing = bridge('@buzz/trace') == 1

local function reset()
    bridge('@buzz/reset')
    M.lastId = nil
    M.lastIteration = nil
end

function M.install()
    if type(PrepareForAndStartGame) == 'function' and PrepareForAndStartGame ~= M.start then
        local original = PrepareForAndStartGame
        M.start = function(...)
            reset()
            return original(...)
        end
        PrepareForAndStartGame = M.start
    end
    if type(PrepareForAndEndGame) == 'function' and PrepareForAndEndGame ~= M.finish then
        local original = PrepareForAndEndGame
        M.finish = function(...)
            reset()
            return original(...)
        end
        PrepareForAndEndGame = M.finish
    end
    local setCurrent = SetQuestionForCurrentIteration
    local draw = SetQuestionIntoCacheForCurrentIteration
    local speechId = GetCurrentQuestionSpeechId
    local resourceType = GetCachedQuestionResourceType
    if type(setCurrent) ~= 'function' or setCurrent == M.wrapper or type(draw) ~= 'function'
       or type(speechId) ~= 'function' or type(resourceType) ~= 'function' then return end
    -- A new definition: a round loaded the script again, so its iteration count starts over.
    M.lastId = nil
    M.lastIteration = nil
    local function iteration()
        if type(GetRoundIterationNumber) ~= 'function' then return nil end
        return GetRoundIterationNumber()
    end
    -- True when the current question was not asked before in this game.
    local function fresh()
        local id = speechId()
        -- Speech filenames are decimal strings (e.g. 6010300001). Converting
        -- them to a guest float would collapse hundreds of different IDs.
        if type(id) == 'number' and id > 0 then id = string.format('%.0f', id) end
        if type(id) ~= 'string' or not string.find(id, '^%d+$') or id == '0'
           or string.sub(id, -5) == '00000' then return true end
        local step = iteration()
        -- The same question set again in the same iteration.
        local round = type(GetCurrentRoundInGame) == 'function' and GetCurrentRoundInGame()
        if step ~= nil and M.lastId == id and M.lastIteration == step and M.lastRound == round then return true end
        if bridge('@buzz/seen/' .. id) == 1 then return false end
        M.lastId = id
        M.lastIteration = step
        M.lastRound = round
        return true
    end
    M.wrapper = function(...)
        local kind = resourceType()
        if tracing then bridge('@buzz/log/resource/' .. tostring(kind)) end
        setCurrent(...)
        if fresh() then return end
        for attempt = 1, 12 do
            draw()
            if resourceType() == kind then
                if type(SetupCachedQuestionAnswerOrder) == 'function' then SetupCachedQuestionAnswerOrder() end
                setCurrent(...)
                if fresh() then return end
            end
        end
    end
    SetQuestionForCurrentIteration = M.wrapper
end
M.install()
)lua";

constexpr char register_plan_policy[]=R"lua(
if BuzzRoundFix then BuzzRoundFix.registerPlan() end
)lua";
struct LuaChunk {
    const char* source;
    uint32_t length;
    const char* name;
    uint32_t address = 0;
};
LuaChunk registration{register_plan_policy, sizeof(register_plan_policy)-1, "@buzz-port/registration"};
LuaChunk rounds{rounds_policy, sizeof(rounds_policy)-1, "@buzz-port/rounds"};
LuaChunk questions{questions_policy, sizeof(questions_policy)-1, "@buzz-port/questions"};
LuaChunk store{store_policy, sizeof(store_policy)-1, "@buzz-port/hide-psn-store"};
LuaChunk buzzer_test{buzzer_test_policy, sizeof(buzzer_test_policy)-1, "@buzz-port/buzzer-test-exit"};

bool option(const char* name){
    const auto value=getenv(name);
    if(!value)return true;
    if(!strcmp(value,"0"))return false;
    if(!strcmp(value,"1"))return true;
    fprintf(stderr,"[frontend] %s must be 0 or 1\n",name);std::exit(2);
}
void drain(ppu_context* c){while(g_trampoline_fn){auto fn=g_trampoline_fn;g_trampoline_fn=nullptr;fn(c);}}
void no_np_account(ppu_context* c){
    // Lua C ABI: one boolean result, not a fake successful PSN login.
    c->gpr[4]=0;func_0046B8F8(c);drain(c);c->gpr[3]=1;
    static bool logged=false;if(!logged){logged=true;fprintf(stderr,"[frontend] offline: Network.HasUserNpAccount=false (normal no-account boot path)\n");}
}

// Lua numbers in this title use a 32-bit float and tag 3. Reuse the
// argument slots for return values so the guest stack never needs growing.
struct RoundOptions { float flags, count; };
std::mutex plan_mutex;
std::map<std::string, RoundOptions> plans;
std::string active_game;
bool trace_rounds = false;
std::set<std::string> asked;

float number(uint32_t slot) {
    if (vm_read32(slot+4) != 3) return 0;
    auto bits = vm_read32(slot);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}
void result(uint32_t slot, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    vm_write32(slot, bits);
    vm_write32(slot+4, 3);
}
BuzzFrontendInclude pack_message(const std::string& msg, uint32_t base, uint32_t top) {
    using Target = BuzzFrontendInclude;
    std::lock_guard lock(plan_mutex);
    if (msg == "trace") {
        result(base, trace_rounds ? 1 : 0);
        return Target::one_result;
    }
    if (trace_rounds && (msg.compare(0, 4, "log/") == 0 || msg.compare(0, 6, "start/") == 0))
        fprintf(stderr, "[rounds] %s %s\n", active_game.c_str(), msg.c_str());
    if (msg.compare(0, 4, "add/") == 0 && top == base+24) {
        const float flags = number(base+8), count = number(base+16);
        if (flags >= 1 && flags <= 31 && count >= 0 && count <= 16777216)
            plans[msg.substr(4)] = {flags, count};
    } else if (msg.compare(0, 6, "start/") == 0) {
        active_game = msg.substr(6);
        asked.clear();
    } else if (msg == "reset") {
        asked.clear();
    } else if (msg.compare(0, 6, "round/") == 0 && top == base+16) {
        const auto it = plans.find(active_game + "/" + msg.substr(6));
        if (trace_rounds)
            fprintf(stderr, "[rounds] %s %s flags=%g count=%g\n", active_game.c_str(), msg.c_str(),
                    it == plans.end() ? 0 : it->second.flags, it == plans.end() ? 0 : it->second.count);
        result(base, it == plans.end() ? 0 : it->second.flags);
        result(base+8, it == plans.end() ? 0 : it->second.count);
        return Target::two_results;
    } else if (msg.compare(0, 5, "seen/") == 0 && top == base+8) {
        result(base, !active_game.empty() && !asked.insert(msg.substr(5)).second ? 1 : 0);
        return Target::one_result;
    }
    return Target::consumed;
}
}
bool buzz_frontend_needs_include(){return script_memory!=0;}
BuzzFrontendInclude buzz_frontend_target_include(uint32_t L){
    using Target = BuzzFrontendInclude;
    if(!script_memory||!L)return Target::none;
    const auto base=vm_read32(L+12),top=vm_read32(L+8);
    if(top<base+8||vm_read32(base+4)!=4)return Target::none;
    const auto string=vm_read32(base);
    if(!string)return Target::none;
    char name[128]{};
    for(unsigned i=0;i<sizeof(name)-1;++i){const auto c=char(vm_read8(string+16+i));
        if(!c)break;name[i]=(c>='A'&&c<='Z')?char(c-'A'+'a'):c;}
    if(!strncmp(name,"@buzz/",6))return pack_message(name+6,base,top);
    if(!strcmp(name,"generated/roundsetup") || !strcmp(name,"generated/roundsetup.clu"))
        return Target::registration;
    const char* leaf=strrchr(name,'/');leaf=leaf?leaf+1:name;
    if(!strcmp(leaf,"buzzertest")||!strcmp(leaf,"buzzertest.clu"))return Target::buzzer_test;
    auto matches = [leaf](const char* stem) {
        const auto n = strlen(stem);
        return !strncmp(leaf, stem, n) && (!leaf[n] || !strcmp(leaf+n, ".clu"));
    };
    if(matches("menu_callbacks"))return Target::menu;
    if(matches("quizsupportcode_piefight") || matches("piefightround") || matches("piefightroundstart"))
        return Target::rounds;
    if(matches("roundthemenames") || matches("answerbarsupport") || matches("menubranch_home"))return Target::rounds;
    if(matches("quizsupportcode_rounds") || matches("quizsupportcode_startend"))return Target::questions;
    return Target::none;
}
static void run_policy(ppu_context* original,uint32_t L,const LuaChunk& chunk){
    // Use the same guest Lua thread before registration or after script load.
    // Preserve the original PPU return context and restore the Lua stack
    // by logical index (GC may relocate it), including on a compile/run error.
    auto call=*original;auto* previous=g_active_ctx;g_active_ctx=&call;
    call.gpr[3]=L;func_0046B388(&call);drain(&call);const auto top=call.gpr[3];
    call.gpr[3]=L;call.gpr[4]=chunk.address;call.gpr[5]=chunk.length;
    call.gpr[6]=chunk.address+chunk.length;func_0047CD10(&call);drain(&call);
    int status=int(call.gpr[3]);
    if(!status){call.gpr[3]=L;call.gpr[4]=0;call.gpr[5]=0;call.gpr[6]=0;
        func_0046C3F0(&call);drain(&call);status=int(call.gpr[3]);}
    call.gpr[3]=L;call.gpr[4]=top;func_0046B3A0(&call);drain(&call);
    g_active_ctx=previous;
    fprintf(stderr,"[frontend] %s (Lua status=%d)\n",chunk.name,status);
}
void buzz_frontend_apply_policy(ppu_context* original,uint32_t L,BuzzFrontendInclude target){
    using Target = BuzzFrontendInclude;
    switch(target){
    case Target::menu:
        if(hide_store)run_policy(original,L,store);
        run_policy(original,L,rounds);
        break;
    case Target::rounds: run_policy(original,L,rounds); break;
    case Target::questions: run_policy(original,L,questions); break;
    case Target::buzzer_test: run_policy(original,L,buzzer_test); break;
    case Target::registration:
        run_policy(original,L,rounds);
        run_policy(original,L,registration);
        break;
    default: break;
    }
}
void buzz_register_frontend_policy(){
    trace_rounds = getenv("BUZZ_TRACE_ROUNDS") && option("BUZZ_TRACE_ROUNDS");
    offline=option("BUZZ_OFFLINE");hide_store=option("BUZZ_HIDE_PSN_STORE");
    script_memory=0;
    // The disc generator rebinds this version guard and the Lua API calls.
    if(vm_read32(0x833098)!=0x6e5980||vm_read32(0x83f008)!=0x12b760){
        fprintf(stderr,"[frontend] unsupported title bindings; policy disabled\n");offline=hide_store=false;return;
    }
    if(offline)ppu_register_function(0x12b760,no_np_account);
    script_memory=vm_stack_allocate(&g_vm_stack_alloc,65536);
    if(!script_memory||vm_commit(script_memory,65536)!=0){
        script_memory=0;
        hide_store=false;
        fprintf(stderr,"[frontend] script allocation failed\n");
    }else{
        static_assert(sizeof(store_policy) + sizeof(buzzer_test_policy) + sizeof(rounds_policy)
                      + sizeof(questions_policy) + sizeof(register_plan_policy) + 256 < 65536, "Lua policies and names must fit guest memory");
        uint32_t address=script_memory;
        for(auto* chunk : {&store, &buzzer_test, &rounds, &questions, &registration}){
            chunk->address=address;
            const auto name_size=strlen(chunk->name)+1;
            memcpy(vm_base+address,chunk->source,chunk->length);
            memcpy(vm_base+address+chunk->length,chunk->name,name_size);
            address+=chunk->length+uint32_t(name_size);
        }
    }
    fprintf(stderr,"[frontend] offline=%d hide-psn-store=%d; set each BUZZ_* option to 0 for original behavior\n",offline?1:0,hide_store?1:0);
}
