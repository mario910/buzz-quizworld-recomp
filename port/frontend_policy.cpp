// Game-specific frontend policy applied to the original scripts at runtime.
#include "ppu_recomp.h"
#include "frontend_policy.h"
#include "builtin_rounds.h"
#include "mod_catalog.h"
#include "round_caption.h"
#include "round_feedback.h"
#include "globe_audio.h"
#include "../ps3recomp/runtime/memory/vm.h"
#include <algorithm>
#include "gameplay_api.h"
#include "frontend_api.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>
#include <string>
#ifdef BUZZ_ROUND_VOICES
void buzz_round_voice(unsigned, const std::string&, const std::string&);
#endif

extern "C" {
void ppu_register_function(uint64_t,void(*)(ppu_context*));
extern vm_stack_alloc g_vm_stack_alloc;
extern PPU_THREAD_LOCAL ppu_context* g_active_ctx;
extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
}
namespace {
bool offline=false,hide_store=false;
uint32_t script_memory=0;
std::mutex route_mutex;
// One title process, but separate Lua VMs for the frontend and RoundEnd.
// Values select an existing Lua argument; no guest string pointer is retained.
std::map<std::string, unsigned> round_routes;
std::map<unsigned, uint32_t> round_mounts;
unsigned active_round_pack=0;
unsigned pack_number(const char* p){
    unsigned value=0;
    for(unsigned i=0;i<4;++i){
        if(p[i]<'0'||p[i]>'9')return 0;
        value=value*10+unsigned(p[i]-'0');
    }
    return value;
}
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
            local wide = string.match(params[2], '^p(%d+)QtvWideGame4p$')
            id = id or wide
            if id and tonumber(id) >= 101 and type(home.BuildMenu) == 'function'
               and type(home.SetGameLaunchParams) == 'function' then
                item._ActivationCallback = home.SetGameLaunchParams
                item._ActivationParam = {params[1], params[2], 'GAMEPLAN_PACK_8P', 'p' .. id .. (wide and 'QtvWideGame8p' or 'PackGame8p')}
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
        -- The new selector can launch either mixed design. Older Studio
        -- packs only carry the original four-player one.
        if type(name)=='string' then
            local four = params[1]=='GAMEPLAN_PACK_4P'
            local eight = params[1]=='GAMEPLAN_PACK_8P'
            local id = four and (string.match(lower(name),'^p(%d+)qtvpackgame4p$') or
                                 string.match(lower(name),'^p(%d+)qtvwidegame4p$')) or
                       eight and string.match(lower(name),'^p(%d+)qtvwidegame8p$')
            if id then
                local copy = {}
                for k,v in pairs(params) do copy[k]=v end
                copy[1]='GAMEPLAN_BUZZ_QTV_'..id..(eight and '_8P' or '')
                params=copy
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

function M.install()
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
// RoundEnd starts a fresh Lua environment. In particular it must unload
// exactly the QAK that Frontend3 loaded. Read the selected DLC's own mapping
// (not its registration script, which mutates game plans). Ordinary games
// and non-Studio packs retain the stock (file, directory) pair.
constexpr char round_packages_policy[]=R"lua(
if BuzzPortRoundRoutingInstalled then return end
local tried = {}
local function route(info, name, nextRound)
    return function(index)
        local file, pack = info(index)
        if type(pack) ~= 'string' or type(file) ~= 'string' then return file, pack end
        local id = string.match(string.upper(pack), '^PACK(%d%d%d%d)$')
        if not id then return file, pack end
        local key = string.lower(pack .. '/' .. file)
        local kind
        if nextRound then kind = name()
        else kind = IncludeScript('@buzz-port/recall-round', key, '', 'AllThatApply', 'PointStealer',
                                  'TopRank', 'FactOrFiction', 'HigherLower', 'Globetrotter', 'Rollover', 'Virus', 'PicturePerfect') end
        local ordinary = file
        if kind == 'AllThatApply' or kind == 'PointStealer' or kind == 'TopRank' or
           kind == 'FactOrFiction' or kind == 'HigherLower' or kind == 'Globetrotter' or
           kind == 'Rollover' or kind == 'Virus' or kind == 'PicturePerfect' then
            if not tried[id] then
                tried[id] = true
                IncludeScript('Generated/BuzzRoutes' .. id)
            end
            local routes = BuzzPackRoundFiles and BuzzPackRoundFiles[key]
            if routes then file = routes[kind] or file end
        end
        if nextRound then IncludeScript('@buzz-port/remember-round', key, file ~= ordinary and kind or '',
                                       index == 1 and 'first' or '') end
        return file, pack
    end
end
GetCurrentRoundPackageInfo = route(GetCurrentRoundPackageInfo, GetCurrentRoundName, false)
GetNextRoundPackageInfo = route(GetNextRoundPackageInfo, GetNextRoundName, true)
BuzzPortRoundRoutingInstalled = true
BuzzPackRoutingInstalled = true
)lua";
LuaChunk round_packages{round_packages_policy, sizeof(round_packages_policy)-1, "@buzz-port/round-packages"};
constexpr char support_install[] = "BuzzGameplay.install('support')";
LuaChunk support{support_install, sizeof(support_install)-1, "@buzz-port/round-support"};
constexpr char pie_install[] = "BuzzGameplay.install('pie')";
constexpr char eliminator_install[] = "BuzzGameplay.install('eliminator')";
LuaChunk api{gameplay_api, sizeof(gameplay_api)-1, "@buzz-port/gameplay"};
LuaChunk pie{pie_install, sizeof(pie_install)-1, "@buzz-port/pie"};
LuaChunk eliminator{eliminator_install, sizeof(eliminator_install)-1, "@buzz-port/eliminator"};
constexpr char early_run[] = "BuzzFrontend.run(false)";
constexpr char menu_run[] = "BuzzFrontend.run(true)";
LuaChunk front{frontend_api, sizeof(frontend_api)-1, "@buzz-port/frontend"};
LuaChunk early{early_run, sizeof(early_run)-1, "@buzz-port/early"};
LuaChunk menu_ready{menu_run, sizeof(menu_run)-1, "@buzz-port/menu"};
std::vector<LuaChunk> menu_hooks, gameplay_hooks, frontend_hooks;
void load_hook(const std::string& id, const char* file, std::vector<LuaChunk>& hooks) {
    std::ifstream input(buzz_mods::folder(id)/file,std::ios::binary|std::ios::ate);
    const auto size=input.tellg();
    if(size<=0 || size>256*1024)return;
    const auto length=uint32_t(size);
    const auto bytes=length+uint32_t(id.size())+1;
    const auto ptr=vm_stack_allocate(&g_vm_stack_alloc,bytes);
    if(!ptr || vm_commit(ptr,bytes)!=0)return;
    input.seekg(0);
    if(!input.read(reinterpret_cast<char*>(vm_base+ptr),length))return;
    memcpy(vm_base+ptr+length,id.c_str(),id.size()+1);
    hooks.push_back({nullptr,length,id.c_str(),ptr});
}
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
// The buzzer material uses a 512x512 BC1 face. Only the artwork changes,
// the game's bumper owns the bevel, lights, particles and camera.
static bool disc_pixel(unsigned kind,int x,int y){
    const int r=x*x+y*y;
    if(kind==6) return r<132*132 && (r>116*116 || std::abs(y)<8 || std::abs(std::abs(y)-64)<7 ||
                           std::abs(x)<7 || std::abs(3*x*x+y*y-14600)<2000);
    if(kind==7) return (std::abs(x)<115 && y>20 && y<117 && (y-20)%36<25) ||
                         (r+120*y+3600<68*68 && (r+120*y+3600>51*51 || std::abs(x)<9 || std::abs(y+60)<9));
    if(kind==8) return (r<81*81 && (x+28)*(x+28)+(y+19)*(y+19)>17*17 &&
                        (x-25)*(x-25)+(y-26)*(y-26)>21*21) ||
                        (r<131*131 && (std::min)({std::abs(x),std::abs(y),std::abs(std::abs(x)-std::abs(y))})<(r>111*111?19:10));
    if(kind==9) return std::abs(x)<146 && std::abs(y)<110 && (x+146)%74<64 && (y+110)%74<64 &&
                         !(x>76 && y<-40);
    if(kind==1){
        const int ax=std::abs(x);
        return (ax<39 && y>=-115 && y<=100) ||
               (ax>=51 && ax<=129 && y>=(x<0?-50:0) && y<=100);
    }
    if(kind==2){
        if(x>0) return std::abs(y)<72 && std::abs(x-85)<72 &&
                       std::abs(std::abs(x-85)-std::abs(y))<25;
        return x>=-167 && x<-4 && std::abs(y-(x<-99?x+148:-1.35*(x+99)+49))<28;
    }
    if(kind==4){ // Two checked answers.
        const int row=y+(y<0?72:-72);
        const bool tick=x>=-147 && x<=-32 && std::abs(row-(x<-107?x+139:-1.05*(x+107)+32))<20;
        return tick || (x>=-2 && x<=147 && std::abs(row)<16);
    }
    if(kind==5){ // A point token moving from one player to the other.
        const int r=(x-52)*(x-52)+y*y;
        return (r>=94*94 && r<=124*124) ||
               (std::abs(x-52)<56 && std::abs(y)<17) ||
               (std::abs(x-52)<17 && std::abs(y)<56) ||
               (x<=-94 && x>=(std::abs(y)<15?-178:-150) &&
                (std::abs(y)<15 || std::abs(std::abs(y)-58)<14));
    }
    if(x>0){x=-x;y=-y;}
    const int dx=std::abs(x+85);
    return (dx<29 && y>=-55 && y<=113) || (y>=-122 && y<-28 && dx<(y+122)*.8);
}
static void draw_disc(unsigned kind,unsigned char* dst){
    const int rgb[][3]={{0,0,0},{15,99,220},{152,41,194},{14,168,88},{236,86,10},{12,138,182},{0,144,167},{245,151,9},{99,178,35},{124,60,208}};
    for(int y=-256;y<256;y+=4)for(int x=-256;x<256;x+=4){
        const int edge=(x*x+y*y)/470;
        const int glow=(std::max)(0,100-((x+44)*(x+44)+(y+127)*(y+127))/195);
        auto channel=[&](int i){return (std::min)(255,rgb[kind][i]*(280-edge)/256+glow);};
        const unsigned color=(channel(0)>>3)<<11 | (channel(1)>>2)<<5 | (channel(2)>>3);
        *dst++=255;*dst++=255;*dst++=static_cast<unsigned char>(color);*dst++=static_cast<unsigned char>(color>>8);
        for(int j=0;j<4;j++){
            unsigned mask=0;
            for(int i=0;i<4;i++)
                if(!disc_pixel(kind,x+i,y+j))mask|=1u<<(2*i);
            *dst++=static_cast<unsigned char>(mask);
        }
    }
}
// BCES00647 1.02: use the same texture lookup as the bumper at 0x8bfa0.
// Only borrow the FF face between Initialise and EndRoundBumpers. Never
// retain a guest address across scene changes or modify an on-disk asset.
static bool classic_disc(ppu_context* call,unsigned kind){
    if(uint32_t(call->gpr[2])!=0x855c28 || vm_read32(0x840960)!=0x16892c)return false;
    constexpr uint32_t face=0x0bd9d0fe; // BZ9_RB_ROUNDICON_FF.GTF
    call->gpr[3]=face;call->gpr[4]=1;call->gpr[5]=0;
    func_002C51E0(call);drain(call);
    const uint32_t tex=uint32_t(call->gpr[3]);
    if(!tex || vm_read32(tex+4)!=face || vm_read32(tex+32)!=0x86010200 ||
       vm_read32(tex+40)!=0x02000200 || vm_read32(tex+44)!=0x00010000)return false;
    const auto offset=vm_read32(tex+52);
    if(!offset || offset>0x0ffe0000 || offset!=vm_read32(tex+16))return false;
    auto* data=vm_base+0xc0000000u+offset;
    static unsigned char original[131072],replacement[131072];
    static bool borrowed=false;
    const bool ours=borrowed && !memcmp(data,replacement,sizeof(replacement));
    if(!kind){
        if(ours)memcpy(data,original,sizeof(original));
        borrowed=false;
        return ours;
    }
    if(!ours)memcpy(original,data,sizeof(original));
    draw_disc(kind,replacement);
    memcpy(data,replacement,sizeof(replacement));
    borrowed=true;
    return true;
}
static const std::string round_code = std::string(roundBumperScript) + builtinPrelude +
    builtinDispatch + classicScript + "\nend\n";
static LuaChunk builtin{round_code.c_str(),uint32_t(round_code.size()),"@buzz-port/rounds"};
static void run_policy(ppu_context* original,uint32_t L,const LuaChunk& chunk);
bool buzz_frontend_needs_include(){return script_memory!=0;}
bool buzz_frontend_route_call(ppu_context* c, uint32_t L, BuzzFrontendInclude target){
    if(target==BuzzFrontendInclude::builtin){
        run_policy(c,L,builtin);
        c->gpr[3]=0;
        return true;
    }
    if(target==BuzzFrontendInclude::globe || target==BuzzFrontendInclude::travel ||
       target==BuzzFrontendInclude::reaction){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        auto text=[&](uint32_t slot)->std::string {
            if(slot>=top || vm_read32(slot+4)!=4)return {};
            const auto arg=vm_read32(slot);
            if(!arg || vm_read32(arg+12)>512)return {};
            return std::string(reinterpret_cast<const char*>(vm_base+arg+16),vm_read32(arg+12));
        };
        if(target==BuzzFrontendInclude::reaction){
            const auto event=text(base+16);
            buzz_feedback::notify(event);
#ifdef BUZZ_ROUND_VOICES
            static const char* names[]={"good","perfect","miss","close","steal","rival",
                "where","next","grow","pot","virus","cured","tiles","solved","last","order"};
            for(unsigned i=0;i<sizeof(names)/sizeof(*names);++i)
                if(event==names[i]) { buzz_round_voice(10+i,text(base+8),{}); break; }
#endif
            c->gpr[3]=0;
            return true;
        }
        if(target==BuzzFrontendInclude::travel){
            const auto event=text(base+16);
            if(event=="speaking"){
                c->gpr[4]=buzz_globe::speaking.load();
                func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
            }
            c->gpr[4]=buzz_globe::playAudio(text(base+8),event,text(base+24));
            func_0046B8F8(c);drain(c);c->gpr[3]=1;
            return true;
        }
        buzz_globe::Frame frame;
        if(buzz_caption::available && top>=base+32 && vm_read32(base+28)==3){
            const uint32_t bits=vm_read32(base+24);
            memcpy(&frame.seconds,&bits,sizeof(bits));
            if(frame.seconds>=-2 && frame.seconds<=6){
                frame.source=text(base+8);
                frame.destination=text(base+16);
                for(unsigned i=0;i<4;i++)frame.options[i]=text(base+32+i*8);
            }
        }
        c->gpr[4]=frame.active();
        buzz_globe::publish(std::move(frame));
        func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target==BuzzFrontendInclude::caption){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        bool ok=false;
        if(top==base+24 && vm_read32(base+12)==4 && vm_read32(base+20)==3){
            const auto arg=vm_read32(base+8);
            const uint32_t bits=vm_read32(base+16);
            float seconds;
            memcpy(&seconds,&bits,sizeof(seconds));
            if(arg && vm_read32(arg+12)<=128u)
                ok=buzz_caption::update(reinterpret_cast<const char*>(vm_base+arg+16),seconds);
        }
        c->gpr[4]=ok;func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target==BuzzFrontendInclude::disc){
        const auto base=vm_read32(L+12),top=vm_read32(L+8);
        const auto slot=base+8;
        unsigned kind=0;
        if((top==base+16 || top==base+32) && vm_read32(slot+4)==4){
            const auto arg=vm_read32(slot);
            if(arg && vm_read32(arg+12)<=16){
                const auto* name=reinterpret_cast<const char*>(vm_base+arg+16);
                kind=!strcmp(name,"TopRank")?1:!strcmp(name,"FactOrFiction")?2:!strcmp(name,"HigherLower")?3:
                     !strcmp(name,"AllThatApply")?4:!strcmp(name,"PointStealer")?5:
                     !strcmp(name,"Globetrotter")?6:!strcmp(name,"Rollover")?7:
                     !strcmp(name,"Virus")?8:!strcmp(name,"PicturePerfect")?9:0;
            }
        }
        auto call=*c;auto* prev=g_active_ctx;g_active_ctx=&call;
        buzz_caption::update("",0);
        const bool ok=classic_disc(&call,kind);
#ifdef BUZZ_ROUND_VOICES
        if(!kind) buzz_round_voice(0,{}, {});
        else if(ok && top==base+32 && vm_read32(base+20)==4){
            auto text=[](uint32_t pos)->std::string{
                if(vm_read32(pos+4)!=4)return {};
                auto arg=vm_read32(pos);
                if(!arg || vm_read32(arg+12)>128)return {};
                return std::string(reinterpret_cast<const char*>(vm_base+arg+16),vm_read32(arg+12));
            };
            buzz_round_voice(kind,text(base+16),text(base+24));
        }
#endif
        g_active_ctx=prev;
        c->gpr[4]=ok;func_0046B8F8(c);drain(c);c->gpr[3]=1;return true;
    }
    if(target!=BuzzFrontendInclude::remember && target!=BuzzFrontendInclude::recall)return false;
    const uint32_t base=vm_read32(L+12),top=vm_read32(L+8);
    const unsigned argc=target==BuzzFrontendInclude::remember?4:(top==base+64?8:12);
    if(top<base || top-base!=argc*8){c->gpr[3]=0;return true;}
    auto arg=[&](unsigned index){
        std::string result;
        const uint32_t slot=base+8*index;
        if(slot>=top||vm_read32(slot+4)!=4)return result;
        const uint32_t ptr=vm_read32(slot);
        if(!ptr)return result;
        const auto size=vm_read32(ptr+12);
        if(size>64)return result;
        for(unsigned i=0;i<size;++i)result.push_back(char(vm_read8(ptr+16+i)));
        return result;
    };
    const auto key=arg(1);
    unsigned result=3; // third argument is the ordinary-round fallback
    if(target==BuzzFrontendInclude::remember){
        const auto kind=arg(2);
        std::lock_guard<std::mutex> lock(route_mutex);
        if(arg(3)=="first")active_round_pack=0;
        const unsigned slot=kind=="AllThatApply"?4:kind=="PointStealer"?5:
                            kind=="TopRank"?6:kind=="FactOrFiction"?7:kind=="HigherLower"?8:kind=="Globetrotter"?9:
                            kind=="Rollover"?10:kind=="Virus"?11:kind=="PicturePerfect"?12:0;
        if(slot && key.size()>9 && key.compare(0,4,"pack")==0 && key[8]=='/'){
            round_routes[key]=slot;
            active_round_pack=pack_number(key.c_str()+4);
        }
        else round_routes.erase(key);
        c->gpr[3]=0;
    }else{
        {
            std::lock_guard<std::mutex> lock(route_mutex);
            auto it=round_routes.find(key);if(it!=round_routes.end())result=it->second;
        }
        // Return a string already owned by THIS Lua VM.
        c->gpr[4]=result<=argc?result:3;func_0046B3A0(c);drain(c);c->gpr[3]=1;
    }
    return true;
}
// The retail resolver excludes low-priority DLC mounts from a wildcard
// search between rounds. Its own manifest gives us the selected runtime
// mount ID (not the DLC number). Only pin Studio scripts and the exact Quiz TV presentation files.
// The resolver receives a resource-relative filename, without its directory.
static bool round_media(const char* name){
    for(const char* file:{"bcl-mx_ata.sdi","bcl-mx_ps.sdi","bcl-mx_tr.sdi","bcl-mx_fof.sdi","bcl-mx_wso.sdi","bcl-mx_gt.sdi","bcl-mx_ro.sdi","bcl-mx_vi.sdi","bcl-mx_pp.sdi",
                          "bcl-bl_tr.rsf","bcl-bl_fof.rsf","bcl-bl_wso.rsf"})
        if(!strcmp(name,file))return true;
    if(!strcmp(name,"bqc-bl_ata.rsf") || !strcmp(name,"bqc-bl_ata_clock.rsf") ||
       !strcmp(name,"bqc-bl_ps.rsf"))return true;
    if(strncmp(name,"bqc-rb_",7) && strncmp(name,"bqc-mx_",7))return false;
    const char* theme=name+7;
    const char* suffix=strchr(theme,'_');
    if(!suffix || (strcmp(suffix,"_ata.sdi") && strcmp(suffix,"_ps.sdi")))return false;
    for(const char* allowed:{"default","knowledge","music","sports","lifestyle","tvcinema"})
        if(size_t(suffix-theme)==strlen(allowed) && !strncmp(theme,allowed,strlen(allowed)))return true;
    return false;
}
void buzz_frontend_resolve_round_resource(ppu_context* c, void (*resolve)(ppu_context*)){
    const uint32_t h=uint32_t(c->gpr[3]);
    if(!script_memory || vm_read32(h+0x504)!=0xffff){
        resolve(c);return;
    }
    auto lower=[](uint8_t v){return char(v>='A'&&v<='Z'?v+('a'-'A'):v);};
    char name[64]{};
    name[0]=lower(vm_read8(h+0x400));
    if(name[0]!='g' && name[0]!='b'){resolve(c);return;}
    for(unsigned i=1;i<sizeof(name)-1;++i){
        name[i]=lower(vm_read8(h+0x400+i));
        if(!name[i])break;
    }
    const bool media=round_media(name);
    if(!media && vm_read32(h+0x508)!=6){resolve(c);return;}
    constexpr char prefix[]="generated/buzzroutes";
    unsigned manifest=0;
    if(!strncmp(name,prefix,sizeof(prefix)-1) &&
       !strcmp(name+sizeof(prefix)-1+4,".clu"))
        manifest=pack_number(name+sizeof(prefix)-1);
    if(!media && !manifest && strncmp(name,"buzzmod_",8) && strcmp(name,"buzzpointstealerroundstart.clu") &&
       strcmp(name,"buzzallthatapplyroundstart.clu") &&
       strcmp(name,"buzzclassicglobetrotter.clu") && strcmp(name,"buzzclassicrollover.clu") &&
       strcmp(name,"buzzclassicvirus.clu") && strcmp(name,"buzzclassicpictureperfect.clu") &&
       strcmp(name,"buzzclassictoprank.clu") &&
       strcmp(name,"buzzclassicfactorfiction.clu") &&
       strcmp(name,"buzzclassichigherlower.clu") &&
       strcmp(name,"buzzqtvpointstealerroundstart.clu") &&
       strcmp(name,"buzzqtvpointstealerround.clu")){resolve(c);return;}
    uint32_t mount=0xffff;
    {
        std::lock_guard<std::mutex> lock(route_mutex);
        auto it=round_mounts.find(manifest?manifest:active_round_pack);
        if(it!=round_mounts.end())mount=it->second;
    }
    if(mount!=0xffff)vm_write32(h+0x504,mount);
    resolve(c);
    if(!c->gpr[3]){
        if(mount!=0xffff)vm_write32(h+0x504,0xffff);
    }else if(manifest){
        const auto found=vm_read32(c->gpr[3]+0x1c);
        if(found && found!=0xffff){
            std::lock_guard<std::mutex> lock(route_mutex);
            round_mounts[manifest]=found;
        }
    }
}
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
    const bool state=!strcmp(name,"@buzz-port/state");
    if(state || !strcmp(name,"@buzz-port/mod")){
        auto arg=[&](uint32_t slot)->std::string{
            if(slot>=top || vm_read32(slot+4)!=4)return {};
            const auto str=vm_read32(slot);
            if(!str || vm_read32(str+12)>60)return {};
            return std::string(reinterpret_cast<const char*>(vm_base+str+16),vm_read32(str+12));
        };
        const auto key=arg(base+16);
        const bool enabled=state ?
            (top==base+40 && buzz_mods::stateAction(arg(base+8),key,arg(base+24),arg(base+32))) :
            (top==base+16 || (top==base+24 && !key.empty())) &&
            buzz_mods::query(arg(base+8),key);
        vm_write32(base,enabled ? 1 : 0);
        vm_write32(base+4,1); // Lua boolean
        vm_write32(L+8,base+8);
        return Target::one_result;
    }
    if(!strncmp(name,"@buzz/",6))return pack_message(name+6,base,top);
    if(!strcmp(name,"generated/roundsetup") || !strcmp(name,"generated/roundsetup.clu"))
        return Target::registration;
    const char* leaf=strrchr(name,'/');leaf=leaf?leaf+1:name;
    if(!strcmp(name,"@buzz-port/caption"))return Target::caption;
    if(!strcmp(name,"@buzz-port/globe"))return Target::globe;
    if(!strcmp(name,"@buzz-port/reaction"))return Target::reaction;
    if(!strcmp(name,"@buzz-port/travel"))return Target::travel;
    if(!strcmp(name,"@buzz-port/rounds"))return Target::builtin;
    if(!strcmp(name,"@buzz-port/disc"))return Target::disc;
    if(!strcmp(name,"@buzz-port/remember-round"))return Target::remember;
    if(!strcmp(name,"@buzz-port/recall-round"))return Target::recall;
    if(!strcmp(leaf,"roundpackagefunctions")||!strcmp(leaf,"roundpackagefunctions.clu")||
       !strcmp(leaf,"quizsupportcode_roundchoice")||!strcmp(leaf,"quizsupportcode_roundchoice.clu"))return Target::round_packages;
    if(!strcmp(leaf,"buzzertest")||!strcmp(leaf,"buzzertest.clu"))return Target::buzzer_test;
    auto matches = [leaf](const char* stem) {
        const auto n = strlen(stem);
        return !strncmp(leaf, stem, n) && (!leaf[n] || !strcmp(leaf+n, ".clu"));
    };
    // Both LocaleMenu and FrontEnd1 include this after defining their
    // callbacks, before entering the flag selector or buzzer sequence.
    if(!frontend_hooks.empty() && matches("initnetworkconnection"))return Target::frontend;
    if(!gameplay_hooks.empty()){
        if(matches("quizsupportcode_piefight") || matches("piefightround") || matches("piefightroundstart"))
            return Target::pie;
        // EU 1.02 launches EliminatorRound directly. Its coroutine includes
        // QuizSupportCode_OverTheEdge after defining the judgement functions.
        if(matches("quizsupportcode_overtheedge") || matches("eliminatorround"))
            return Target::eliminator;
        if(matches("questiontabsupport") || matches("quizsupportcode_pointstealer") ||
           matches("quizsupportcode_passthebomb") || matches("quizsupportcode_host") ||
           matches("quizsupportcode_cameraangles") || matches("quizsupportcode_eightplayercameras") ||
           matches("passthebombround") || matches("pointstealermixround"))
            return Target::round_support;
    }
    if(matches("menu_callbacks"))return Target::menu;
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
    auto frontend=[&](LuaChunk& stage){
        if(frontend_hooks.empty())return;
        run_policy(original,L,front);
        for(const auto& hook:frontend_hooks)run_policy(original,L,hook);
        run_policy(original,L,stage);
    };
    switch(target){
    case Target::round_packages: run_policy(original,L,round_packages); break;
    case Target::frontend: frontend(early); break;
    case Target::round_support:
    case Target::pie:
    case Target::eliminator:
        run_policy(original,L,api);
        for(const auto& hook:gameplay_hooks)run_policy(original,L,hook);
        run_policy(original,L,target==Target::pie ? pie : target==Target::eliminator ? eliminator : support);
        break;
    case Target::menu:
        if(hide_store)run_policy(original,L,store);
        run_policy(original,L,rounds);
        for(const auto& hook:menu_hooks)run_policy(original,L,hook);
        frontend(menu_ready);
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
    {std::lock_guard<std::mutex> lock(route_mutex);round_routes.clear();round_mounts.clear();active_round_pack=0;}
    trace_rounds = getenv("BUZZ_TRACE_ROUNDS") && option("BUZZ_TRACE_ROUNDS");
    offline=option("BUZZ_OFFLINE");hide_store=option("BUZZ_HIDE_PSN_STORE");
    script_memory=0;
    if (!buzz_mods::assetsResolved) buzz_mods::load();
    menu_hooks.clear();
    gameplay_hooks.clear();
    frontend_hooks.clear();
    // The disc generator rebinds this version guard and the Lua API calls.
    if(vm_read32(0x833098)!=0x6e5980||vm_read32(0x83f008)!=0x12b760){
        fprintf(stderr,"[frontend] unsupported title bindings; policy disabled\n");offline=hide_store=false;return;
    }
    if(offline)ppu_register_function(0x12b760,no_np_account);
    const auto policies = {&store, &buzzer_test, &round_packages, &builtin, &rounds, &questions, &registration, &api, &pie, &eliminator, &support, &front, &early, &menu_ready};
    uint32_t bytes = 0;
    for (auto chunk : policies) bytes += chunk->length + uint32_t(strlen(chunk->name)) + 1;
    script_memory=vm_stack_allocate(&g_vm_stack_alloc,bytes);
    if(!script_memory||vm_commit(script_memory,bytes)!=0){
        script_memory=0;
        hide_store=false;
        fprintf(stderr,"[frontend] script allocation failed\n");
    }else{
        for(const auto& id:buzz_mods::order){
            load_hook(id,"menu.lua",menu_hooks);
            load_hook(id,"frontend.lua",frontend_hooks);
            load_hook(id,"gameplay.lua",gameplay_hooks);
        }
        uint32_t address=script_memory;
        for(auto* chunk : policies){
            chunk->address=address;
            const auto name_size=strlen(chunk->name)+1;
            memcpy(vm_base+address,chunk->source,chunk->length);
            memcpy(vm_base+address+chunk->length,chunk->name,name_size);
            address+=chunk->length+uint32_t(name_size);
        }
    }
    fprintf(stderr,"[frontend] offline=%d hide-psn-store=%d; set each BUZZ_* option to 0 for original behavior\n",offline?1:0,hide_store?1:0);
}
