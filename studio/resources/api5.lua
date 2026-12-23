-- Installed inside each API 5 entry. Guest Lua is 5.1, Studio Lua is 5.4.
do
    local B, bridge = Buzz, IncludeScript
    B.apiVersion = 5
    B.settings = {get=function(key) return bridge('@buzz-port/mod', B.id, key) end}
    B.storage = {}
    function B.storage.get(key, fallback)
        local text=''
        for i=1,60 do
            local byte=bridge('@buzz-port/state',B.id,key,'byte',i)
            if not byte or byte==0 then break end
            text=text..string.char(byte)
        end
        if text=='' then return fallback end
        return text
    end
    function B.settings.choice(key, values, default)
        for _,value in ipairs(values) do
            bridge('@buzz-port/state',B.id,key,'choice',tostring(value))
        end
        return B.storage.get(key,default)
    end
    function B.storage.set(key, value)
        return bridge('@buzz-port/state', B.id, key, 'save', tostring(value))
    end
    function B.storage.is(key, value)
        return bridge('@buzz-port/state', B.id, key, 'is', tostring(value))
    end
    function B.storage.reset(key)
        return bridge('@buzz-port/state', B.id, key, 'reset', '')
    end
    B.players = {}
    function B.players.list()
        local ids = {}
        for i=1,GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() do
            if not HasContestantLeftGame(i) then ids[#ids+1]=i end
        end
        return ids
    end
    B.input = {}
    function B.input.pressed(player,button)
        assert(player>=1 and player<=8 and button>=0 and button<=4)
        return IsButtonPressed(player-1,button)
    end
    function B.input.edges()
        local held={}
        return function(player,button)
            local key=player*5+button
            local prev=held[key]
            held[key]=B.input.pressed(player,button)
            return held[key] and not prev
        end
    end
    B.scoring = {}
    function B.scoring.total(player) return GetContestantTotalPointsForGame(player) end
    function B.scoring.award(player,points)
        assert(points%1==0 and math.abs(points)<=100000)
        SetContestantIterationScore(player,points)
        CalculatePositions()
    end
    B.timers = {}
    function B.timers.start(seconds)
        assert(seconds>=0 and seconds<=3600)
        ShowCountdownTimer(seconds,true)
        UpdateCountdownTimer(seconds)
    end
    function B.timers.update(seconds) UpdateCountdownTimer(math.max(0,seconds)) end
    function B.timers.stop() StopCountdownTimer(); HideCountdownTimer() end
    B.questions = {}
    function B.questions.current()
        local answers={}
        for i=1,4 do answers[i]=Text.DEBUGGetAnswerText(i) end
        return {text=Text.DEBUGGetQuestionText(),answers=answers}
    end
    function B.questions.filter(items,predicate)
        local result={}
        for i,q in ipairs(items) do if predicate(q,i) then result[#result+1]=q end end
        return result
    end
    B.ui = {}
    function B.ui.question(title,answers)
        assert(#answers>0 and #answers<=4)
        QuestionTabSupport.PrepareQuestionTabWithTextString(title)
        AnswerBarSupport.PrepareAnswerBarsWithTextString(answers)
        QuestionTabSupport.PresentQuestionTabWithNamedText()
        AnswerBarSupport.PresentCustomAnswers(0.25,#answers)
        QuestionTabSupport.ForceShowContentsOfQuestionTab()
    end
    function B.ui.withdraw(count)
        QuestionTabSupport.WithdrawQuestion(0.5)
        AnswerBarSupport.WithdrawCustomAnswers(0.35,count)
    end
    function B.ui.result(player,correct)
        local a=AvatarInteraction
        a.Hide_AvatarFace(player,_UI_Panel2D_ReactionIcon)
        a.Update_AvatarFaceIcon(player,_UI_Panel2D_TickCross,correct and 'BZ3_GUI_Tick' or 'BZ3_GUI_Cross',0.5)
        a.Show_AvatarFace(player,_UI_Panel2D_TickCross)
        if correct then a.SetBackgroundTexture_ToCorrect(player)
        else a.SetBackgroundTexture_ToIncorrect(player) end
    end
    B.scene = {draw=function(op,...) return bridge('@buzz-port/scene',B.id,op,...) end}
    B.animation = {play=function(model,anim) return ModelAnimation.StartAnimation(model,anim) end,
                   duration=function(anim) return Animation.GetDuration(anim) end}
    B.audio = {play=function(kind,...) return bridge('@buzz-port/audio',B.id,kind,...) end}
    B.host = {reaction=function(lang,event) return bridge('@buzz-port/reaction',lang,event) end}
    B.rounds = {}
    function B.rounds.start(provider,...)
        assert(bridge('@buzz-port/mod',provider),'Disabled round library')
        bridge('@buzz-port/rounds',provider)
        return BuzzStartRound(...)
    end
    B.playlists = {}
    function B.playlists.plan(plan4,name4,plan8,name8)
        return {plan4,name4,plan8,name8}
    end
    -- Register from frontend.home after the retail home table is available.
    -- Each owner wraps the builder once and keeps its item order on refresh.
    local installed, items, ids = nil, {}, {}
    B.menu = {}
    function B.menu.register(spec)
        assert(type(spec.id)=='string' and type(spec.title)=='string')
        assert(type(spec.onSelect)=='function' or (spec.plan and #spec.plan==4))
        local home=Menu and Menu.Home
        if not home or type(home.GetGameModes)~="function" then return false end
        if installed~=home then
            local original=home.GetGameModes
            home.GetGameModes=function(...)
                local list=original(...)
                for _,item in ipairs(items) do
                    local row={
                        _TitleString={Menu.RAWSTRING,item.title},
                        _TooltipString={Menu.RAWSTRING,item.description or item.title},
                        _ActivationCallback=item.onSelect,
                        _ActivationParam=item.plan or {}
                    }
                    if item.plan then
                        row._ActivationCallback=home.SetGameLaunchParams
                        row._DynamicSubMenu=home.BuildMenu
                        row._HeaderString={Menu.RAWSTRING,item.title}
                    end
                    list:AddMenuItem(row)
                end
                return list
            end
            installed=home
        end
        if not ids[spec.id] then ids[spec.id]=#items+1 end
        items[ids[spec.id]]=spec
    end
end
