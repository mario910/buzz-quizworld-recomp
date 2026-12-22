#pragma once
// Lua adapters based on BuzzQWMods by eftsev. See THIRD_PARTY_NOTICES.md.
constexpr char gameplay_api[] = R"lua(
-- Trusted extensions register once per Lua environment. Rebind when the game
-- reloads a round script. Only wrap a round with an active provider.
if BuzzGameplay then return end
-- Dispatch must not recurse through a wrapped global or the logging bridge.
local type, pairs, ipairs, next, assert, error = type, pairs, ipairs, next, assert, error
local select, unpack, pcall, tostring, tonumber = select, unpack, pcall, tostring, tonumber
local IncludeScript, insert, parts = IncludeScript, table.insert, string.gmatch or string.gfind
local M, loaded, providers = {}, {}, {}
BuzzGameplay = M
function M.loaded(id) return loaded[id] end
-- Claim one initialization attempt per package. A failed factory leaves
-- the event available to later providers, but is never rerun on reload.
function M.begin(id, event)
    if loaded[id] then return false end
    loaded[id] = true
    return not providers[event]
end
function M.context(id)
    return {id=id, apiVersion=2, setting=function(key)
        return IncludeScript('@buzz-port/mod', id, key)
    end}
end
function M.register(id, event, callback)
    assert(type(callback) == 'function', 'Expected a gameplay callback')
    if providers[event] then loaded[id] = true; error('Only one provider allowed for '..event) end
    providers[event], loaded[id] = callback, true
end
local function request(event, context)
    local ok, value = pcall(providers[event], context)
    if ok then return value end
end
local function yes(v) return v == true or v == 1 end
local pie
local function startPie()
    pie = nil
    if type(GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers) ~= 'function'
       or type(GetContestantTotalPointsForGame) ~= 'function'
       or type(SetContestantIterationScore) ~= 'function'
       or type(GetContestantNumberOfLives) ~= 'function' then return end
    local n = GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()
    if not n or n < 2 or n > 8 then return end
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
            if lives <= 0 or (HasContestantLeftGame and yes(HasContestantLeftGame(c))) then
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
    local awards = {}
    for c = 1, state.n do
        local place = 1
        for d = 1, state.n do
            if state.rank[d] > state.rank[c] then place = place + 1 end
        end
        local points = request('pie.scoring', {players=state.n, contestant=c, place=place, original=given[c]})
        if type(points) ~= 'number' or points < 0 or points > 100000 or points % 1 ~= 0 then return end
        awards[c] = points
    end
    -- Validate every result before changing any score.
    for c = 1, state.n do
        local points = awards[c]
        -- Each call adds to the total and replaces the score shown on the panel.
        SetContestantIterationScore(c, -given[c])
        SetContestantIterationScore(c, points)
        if points > 0 and SetContestantAnswered then SetContestantAnswered(c)
        elseif points == 0 and ClearContestantAnsweredState then ClearContestantAnsweredState(c) end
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

M.penalised = {} -- contestant -> true, for the question being judged

local function players()
    if type(GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers) ~= 'function' then return 0 end
    return tonumber(GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers()) or 0
end
local function lives(c)
    return tonumber(GetContestantNumberOfLives(c)) or 0
end


local function ready()
    return type(GetContestantNumberOfLives) == 'function' and type(RemoveOneLifeFromContestant) == 'function'
       and type(ContestantGaveAnswer) == 'function' and type(contestantStats) == 'table'
       and type(OverTheEdgeCommentary) == 'table'
       and type(OverTheEdgeCommentary.HasAContestantAnsweredCorrectlyThisIteration) == 'function'
       and type(OverTheEdgeCommentary.HasAContestantAnsweredIncorrectlyThisIteration) == 'function'
end

-- The players who lose a life because nobody answered this question: only when no player answered
-- at all (a right answer or a wrong one is handled by the game as before), and never a player's
-- last life (nobody falls for not answering; the next question plays, so the round keeps a winner).
function M.choose()
    M.penalised = {}
    if players() < 2 or not ready() then return end
    if type(AmDoingSingleplayerGame) == 'function' and yes(AmDoingSingleplayerGame()) then return end
    if yes(OverTheEdgeCommentary.HasAContestantAnsweredCorrectlyThisIteration()) then return end
    if yes(OverTheEdgeCommentary.HasAContestantAnsweredIncorrectlyThisIteration()) then return end
    local chosen = {}
    for c = 1, players() do
        local stats = contestantStats[c]
        local left = type(HasContestantLeftGame) == 'function' and yes(HasContestantLeftGame(c))
        if type(stats) == 'table' and stats.AliveAtStartOfIteration == true and not left then
            if yes(ContestantGaveAnswer(c)) then return end -- someone answered: the game's rules
            local remaining = lives(c)
            if remaining > 1 then insert(chosen, {contestant=c, lives=remaining}) end
        end
    end
    local penalties = {}
    for _, player in ipairs(chosen) do
        local c = player.contestant
        local take = request('eliminator.no_answers', player)
        if type(take) ~= 'boolean' then return end
        if take then penalties[c] = true end
    end
    M.penalised = penalties
end

function M.any()
    for _ in pairs(M.penalised) do return true end
    return false
end

-- Runs fn with ContestantGaveAnswer and HasAContestantAnsweredIncorrectlyThisIteration answering
-- "yes" for the penalised players.
function M.asWrong(fn, ...)
    if not M.any() or not ready() then return fn(...) end
    local gave, commentary = ContestantGaveAnswer, OverTheEdgeCommentary
    local wrong = commentary.HasAContestantAnsweredIncorrectlyThisIteration
    local myGave = function(c, ...)
        if M.penalised[c] then return true end
        return gave(c, ...)
    end
    local myWrong = function(...) return true end
    ContestantGaveAnswer = myGave
    commentary.HasAContestantAnsweredIncorrectlyThisIteration = myWrong
    local a, b, c = fn(...)
    if ContestantGaveAnswer == myGave then ContestantGaveAnswer = gave end
    if commentary.HasAContestantAnsweredIncorrectlyThisIteration == myWrong then
        commentary.HasAContestantAnsweredIncorrectlyThisIteration = wrong
    end
    return a, b, c
end

local function hook(name, wrapper)
    local fn = _G[name]
    if type(fn) ~= 'function' or fn == M[name] then return end
    M[name] = wrapper(fn)
    _G[name] = M[name]
end

local function installEliminator()
    if type(_G) ~= 'table' then return end
    -- After the judgement: take the lives, then let the round mark them as wrong answers (and
    -- note who falls this question).
    hook('UpdateLocalContestantStats', function(update)
        return function(...)
            M.choose()
            for c in pairs(M.penalised) do RemoveOneLifeFromContestant(c) end
            return M.asWrong(update, ...)
        end
    end)
    -- The red riser and crash.
    hook('ZoomToRelevantContestantAndColourRisers', function(zoom)
        return function(...) return M.asWrong(zoom, ...) end
    end)
    -- Back to neutral after the question; the last use of this question's list.
    hook('UpdateRiserColours', function(colours)
        return function(...)
            local a, b, c = M.asWrong(colours, ...)
            M.penalised = {}
            return a, b, c
        end
    end)
end

-- API 3. Keep one dispatcher per global or table field, even after reloads.
local hooks, bound = {}, {}
local function pack(...) return {n=select('#', ...), ...} end
local function invoke(h, ctx, nextFn)
    local ok, value = pcall(h.fn, ctx, nextFn)
    if ok then return true, value end
    if IncludeScript then IncludeScript('@buzz/log/hook-error/'..h.id..'/'..h.target) end
    return false
end
function M.extension(id, event, declarations, entry)
    if not M.begin(id, event) then return end
    local buzz = M.context(id)
    local api4 = type(event) == 'table'
    local pending = {}
    if api4 then
        for name in pairs(event) do
            assert(not providers[name], 'Only one provider allowed for '..name)
        end
        function buzz.on(name, fn)
            assert(event[name] and type(fn)=='function', 'Undeclared or duplicate gameplay event')
            event[name] = nil
            pending[name] = fn
        end
    end
    buzz.apiVersion, buzz.hook = api4 and 4 or 3, {}
    buzz.log = function(msg)
        if IncludeScript then IncludeScript('@buzz/log/'..id..'/'..tostring(msg)) end
    end
    local staged = {}
    local function binder(kind)
        return function(target, fn)
            local key = kind..':'..target
            assert(declarations[key] and type(fn)=='function', 'Undeclared or duplicate hook '..key)
            declarations[key] = nil
            staged[#staged+1] = {id=id, kind=kind, target=target, fn=fn}
        end
    end
    for _,kind in ipairs({'before','after','around','replace','modifyArgs','modifyReturn'}) do
        buzz.hook[kind] = binder(kind)
    end
    local callback = entry(buzz)
    assert(not next(declarations), 'Missing declared hook')
    if api4 then
        assert(not next(event), 'Missing declared event')
        for name in pairs(pending) do assert(not providers[name], 'Conflicting event '..name) end
        for name, fn in pairs(pending) do providers[name] = fn end
    elseif event ~= '' then
        M.register(id, event, callback)
    end
    for _,h in ipairs(staged) do
        hooks[#hooks+1] = h
    end
end
local function transform(list, ctx, field)
    for _,h in ipairs(list or {}) do
        local ok, values = invoke(h, ctx)
        if ok and type(values)=='table' then
            local n = values.n or #values
            if type(n)=='number' and n>=0 and n<=256 and n%1==0 then
                ctx[field] = pack(unpack(values,1,n))
            end
        end
    end
end
local function dispatch(name, group, original)
    return function(...)
        local ctx = {target=name, args=pack(...)}
        for _,h in ipairs(group.before or {}) do invoke(h, ctx) end
        transform(group.modifyArgs, ctx, 'args')
        local function call(i)
            local h = group.around and group.around[i]
            if h then
                -- Never replay the original after a failed around hook.
                local started, saved, closed
                local function proceed()
                    assert(not started and not closed, 'Continuation expired')
                    started = true
                    saved = pack(call(i+1))
                    return unpack(saved,1,saved.n)
                end
                local result = pack(pcall(h.fn, ctx, proceed))
                closed = true
                if result[1] then return unpack(result,2,result.n) end
                if saved then return unpack(saved,1,saved.n) end
                if started then error(result[2]) end
                return call(i+1)
            end
            if group.replace and #group.replace==1 then
                local result = pack(pcall(group.replace[1].fn, ctx))
                if result[1] then return unpack(result,2,result.n) end
            end
            return original(unpack(ctx.args,1,ctx.args.n))
        end
        ctx.results = pack(call(1))
        transform(group.modifyReturn, ctx, 'results')
        for _,h in ipairs(group.after or {}) do invoke(h, ctx) end
        return unpack(ctx.results,1,ctx.results.n)
    end
end
local function detach()
    for name,b in pairs(bound) do
        if b.owner[b.key]==b.wrapper then b.owner[b.key]=b.original end
    end
    bound = {}
end
-- Resolve aliases before modifying any field. Different paths can refer to
-- one slot, or stop being aliases when a new round replaces a table.
local function attach()
    local slots = {}
    for _,h in ipairs(hooks) do
        local owner,key = _G,nil
        for part in parts(h.target,'[^.]+') do
            if key then owner=owner[key] end
            if type(owner)~='table' then break end
            key=part
        end
        if type(owner)=='table' and owner~=M and type(owner[key])=='function'
           and not (owner==_G and key=='IncludeScript') then
            local fields = slots[owner] or {}
            slots[owner] = fields
            local b = fields[key]
            if not b then
                b = {owner=owner,key=key,original=owner[key],name=h.target,group={}}
                fields[key] = b
                bound[#bound+1] = b
            end
            local list = b.group[h.kind] or {}
            b.group[h.kind] = list
            list[#list+1] = h
        end
    end
    for _,b in ipairs(bound) do
        if b.group.replace and #b.group.replace>1 and IncludeScript then
            IncludeScript('@buzz/log/replace-conflict/'..b.name)
        end
        b.wrapper=dispatch(b.name,b.group,b.original)
        b.owner[b.key]=b.wrapper
    end
end

function M.install(round)
    detach()
    if providers['round.support'] then request('round.support', {round=round}) end
    if round == 'pie' and providers['pie.scoring'] then installPie() end
    if round == 'eliminator' and providers['eliminator.no_answers'] then installEliminator() end
    attach()
end
)lua";
