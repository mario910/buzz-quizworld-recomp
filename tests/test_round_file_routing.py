"""Lua 5.1 contract for the recomp's pack-file hook (optional: pip install lupa).

No game files, extracted scripts or compiled guest functions are required.
"""
from pathlib import Path
import re
import unittest

try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime = None


CLOCK_API = """
    function react(event) end
    function praise() end
    function IsLastRoundIteration() return false end
    clocks = {}
    local function noop() end
    UI_AvatarInterface = {DoBuzzingFlipOn=noop}
    AvatarInteraction = {DoAnimation=noop, Hide_AvatarFace=noop, Hide_AvatarBody=noop,
                         Show_AvatarFace=noop, Update_AvatarFaceIcon=noop,
                         SetBackgroundTexture_ToCorrect=noop, SetBackgroundTexture_ToIncorrect=noop,
                         SetBackgroundTexture_ToNeutral=noop,
                         Update_AvatarFaceText=noop}
    function ShowCountdownTimer(limit, immediate)
      assert(not clock and immediate and limit>0)
      clock = {limit=limit}
      table.insert(clocks,clock)
    end
    function UpdateCountdownTimer(value)
      assert(clock and not clock.stopped and value>=0 and value<=(clock.remaining or clock.limit))
      clock.remaining=value
    end
    function CounterDisplaySetHighValue(value)
      assert(clock and not clock.stopped and value==5)
      clock.reset=value
      clock.remaining=value
    end
    function StopCountdownTimer()
      assert(clock and clock.remaining and not clock.stopped)
      clock.stopped=true
    end
    function HideCountdownTimer()
      assert(clock and clock.stopped)
      clock=nil
    end
"""


def clock_helpers(source):
    return source[source.index("local function startClock"):source.index("local function collect")]


def round_source():
    root = Path(__file__).resolve().parents[1] / "mods/classic-rounds"
    entry = (root / "rounds.lua").read_text(encoding="utf-8")
    return re.sub(r'Buzz[.]include[(]"([^"]+)"[)]',
                  lambda m: (root / m[1]).read_text(encoding="utf-8"), entry)


# Some tests isolate a single Lua section that closes over this helper.
source = round_source()
LIGHT_API = source[source.index("local lit={}"):source.index("function BuzzAliasRoundTables()")]
CLOCK_API += LIGHT_API


def sections(lua):
    return dict(re.findall(r'-- section (\w+)\n(.*?)(?=-- section )', lua, re.S))


@unittest.skipUnless(LuaRuntime, "requires the optional lupa.lua51 test runtime")
class RoundFileRoutingTest(unittest.TestCase):
    def test_result_commentary_varies_without_changing_the_shuffle_or_claiming_false_wins(self):
        commentary = source[source.index("local function resultCommentator"):source.index("local function traceScore")]
        for mode in ("WatchIt", "TuneWarp", "NameThatArtist", "NameThatTune", "Globetrotter", "TopRank"):
            with self.subTest(mode=mode):
                lua = LuaRuntime()
                lua.globals().mode = mode
                lua.execute("""
                    locale="pl"
                    events={}
                    math.random=function() error("changed the game RNG") end
                    function IncludeScript(path, lang, event)
                      assert(path=="@buzz-port/reaction" and lang=="pl")
                      events[#events+1]=event
                    end
                """ + commentary + """
                    for i=1,6 do react('good') end
                    assert(#events==4)
                    for i=2,4 do assert(events[i]~=events[i-1]) end
                    if mode~="TopRank" then
                      local heard={}
                      for _,event in ipairs(events) do heard[event]=true end
                      assert(heard.right and heard.correct and heard.points and heard.good)
                    end
                    react('perfect')
                    react('perfect')
                    react('miss')
                    react('miss')
                    react('rival')
                    assert(events[9]=='rival')
                    if mode=="TopRank" then
                      assert(events[5]=='perfect' and events[6]=='perfect')
                      assert(events[7]=='miss' and events[8]=='miss')
                    else
                      assert(events[5]~=events[6] and events[7]~=events[8])
                    end
                """)

    def test_card_history_spans_native_and_custom_decks(self):
        cards = (Path(__file__).resolve().parents[1] /
                 "mods/classic-rounds/scripts/shared/cards.lua").read_text(encoding="utf-8")
        LuaRuntime().execute("""
            local deck, sourceDeck = {}, {{history='a'},{history='b'},{history='c'}}
            local plays = {a=1,b=1}
            BuzzNoRepeat = {
                plays=function(id) return plays[id] or 0 end,
                pick=function(id) plays[id]=(plays[id] or 0)+1 end
            }
        """ + cards + """
            loadDeck()
            assert(#deck==1 and takeCard(1).history=='c')
            loadDeck()
            assert(#deck==3)
            takeCard();takeCard();takeCard()
            assert(plays.a==2 and plays.b==2 and plays.c==2)
            BuzzNoRepeat=nil
            loadDeck()
            assert(#deck==3 and takeCard(1))
        """)

    def test_music_cards_score_all_seats_and_finish_grouped_video_before_answers(self):
        script = (Path(__file__).resolve().parents[1] /
                  "mods/classic-rounds/scripts/rounds/music.lua").read_text(encoding="utf-8")
        for mode in ("TuneWarp", "NameThatArtist", "NameThatTune", "WatchIt"):
            for count in (2, 4, 8):
                with self.subTest(mode=mode, count=count):
                    lua = LuaRuntime()
                    lua.globals().mode = mode
                    lua.globals().count = count
                    lua.execute("""
                        local function noop() end
                        loadDeck,react=noop,noop
                        function takeCard(index) return table.remove(deck,index) end
                        BuzzerSounds={SetToNoButtons=noop}
                        CameraAngles={SetAssetCameras=noop,
                          AnimateNonAssetCamerasForRoundThatDoesNotHaveAssets=noop}
                        local playing,clips,turns=false,"",0
                        Video={IsStreamErrored=noop,IsStreamDisplaying=function() return true end,
                               IsStreamPlaying=function() return false end}
                        GetTimeNow=noop
                        function startCardMedia(q)
                          assert(not playing)
                          clips=clips..q[9]
                          playing=true
                          return function() playing=false end
                        end
                        function roster()
                          local ids={}
                          for i=1,count do ids[i]=i end
                          return ids
                        end
                        function playCard(q,ids,_,seconds)
                          assert(not playing and seconds==15 and #ids==count)
                          turns=turns+1
                          if mode=="WatchIt" then
                            assert(not q[9] and q[1]==({1,3,2})[turns])
                          else assert(q[10]=="song") end
                          local answers={}
                          for i=1,count do answers[i]=i%2 end
                          return nil,answers,1
                        end
                        function settle(scores)
                          for i=1,count do assert(scores[i]==(i%2)*200) end
                        end
                        deck={}
                        for i=1,3 do
                          local q={i}
                          if mode=="WatchIt" then q[9]=i==2 and "B" or "A" else q[10]="song" end
                          deck[i]=q
                        end
                    """ + script + """
                        assert(musicRound)
                        for i=1,3 do musicTurn() end
                        assert(turns==3 and clips==(mode=="WatchIt" and "AB" or ""))
                    """)

    def test_pack_ticket_changes_only_the_selected_mixed_pack_design(self):
        source = (Path(__file__).resolve().parents[1] / "port/frontend_policy.cpp").read_text(encoding="utf-8")
        chunk = re.search(r'rounds_policy\[\]=R"lua\((.*?)\)lua";', source, re.S)[1]
        # Join the offline literals, including the stock minimum player rule.
        chunk = re.sub(r'\)lua"\n#ifdef BUZZ_REVIVAL\nR"lua\(.*?\)lua"\n#endif\nR"lua\(',
                       lambda m: m[0].split('#else\nR"lua(\n', 1)[1].split(')lua"')[0]
                       if '#else' in m[0] else '', chunk, flags=re.S)
        lua = LuaRuntime()
        lua.execute("function IncludeScript() end; Menu={Callbacks={SetGameLaunch=function(item,args,x) return args[1],args[2],args[3],x end}}")
        lua.execute(chunk)
        lua.execute("wrapped=Menu.Callbacks.SetGameLaunch")
        lua.execute(chunk)
        lua.execute("assert(wrapped==Menu.Callbacks.SetGameLaunch)")
        lua.execute("""
            local launch = Menu.Callbacks.SetGameLaunch
            for _,n in ipairs({'4','8'}) do
                local game='p150QtvWideGame'..n..'p'
                local args={'GAMEPLAN_PACK_'..n..'P',game,false}
                local design,actual=launch(1,args)
                assert(design=='GAMEPLAN_BUZZ_QTV_150'..(n=='8' and '_8P' or ''))
                assert(actual==game and args[1]=='GAMEPLAN_PACK_'..n..'P')
            end
            for _, game in ipairs({'p150QtvPackGame4p', 'p151QtvPackGame4p', 'p150PackGame4p',
                                   'AllPacksGame4p', 'p150QtvPackGame8p'}) do
                local args = {'GAMEPLAN_PACK_4P', game, false}
                local plan, actual, flag, extra = launch(1,args,true)
                local n = string.match(game,'^p(%d+)QtvPackGame4p$')
                assert(plan == (n and ('GAMEPLAN_BUZZ_QTV_'..n) or game=='p150PackGame4p' and 'GAMEPLAN_DEFAULT' or args[1]))
                assert(actual==game and flag==false and extra and args[1]=='GAMEPLAN_PACK_4P')
                args[1]='GAMEPLAN_SOFA_SOFA'
                assert(launch(1,args)==args[1])
            end
        """)
        lua.execute("Menu.Callbacks.SetGameLaunch=function(_,args) return args[1] end")
        lua.execute(chunk)
        lua.execute("assert(Menu.Callbacks.SetGameLaunch(1,{'GAMEPLAN_PACK_4P','p152QtvPackGame4p'})=='GAMEPLAN_BUZZ_QTV_152')")

    def test_quiz_tv_intro_plays_once_and_falls_back_on_error_or_timeout(self):
        source = round_source()
        bridge = re.search(r'(local function playQuizTvIntro.*?)-- section', source, re.S)[1]
        header = round_source()
        shared = re.search(r'(local function playBumper.*?)-- section', header, re.S)[1]
        bridge = shared + "\n" + bridge
        for mode in ("play", "error", "timeout", "missing", "stalled"):
            with self.subTest(mode=mode):
                lua = LuaRuntime()
                lua.globals().mode = mode
                lua.execute("""
                  themes = {p150_music='music'}
                  suffix, withMedia = 'PS', true
                  tick, fallback, brief = 0, 0, 0
                  function GetTimeNow() return tick end
                  function GetTimeDifferenceSecondsNow(t) return tick-t end
                  function GetCurrentRoundPackageInfo(i) assert(i==1); return 'P150_MUSIC' end
                  function DoRoundIntroduction(name, id)
                    assert(name=='PointStealer' and id==17)
                    fallback = fallback+1
                  end
                  original = DoRoundIntroduction
                  function DoBriefRoundIntroduction() brief=brief+1 end
                  function ResumePauseMenuOverUnsafePeriod() resumed=true end
                  CameraAngles = {InitCameraAngles=function() ready=true end}
                  if mode~='missing' then
                    Video = {
                      SetScreensToFmv=function() fmv=true end,
                      OpenStreamLocalised=function(i, movie)
                        assert(fmv and i==0 and movie=='BQC-MX_music_PS.sdi')
                      end,
                      PlayStream=function(i) assert(i==0) end,
                      IsStreamDisplaying=function() return mode~='timeout' and tick>=1 end,
                      IsStreamPlaying=function() return mode=='stalled' or tick<3 end,
                      IsStreamErrored=function() return mode=='error' end,
                      CloseStream=function(i) assert(i==0); closed=true end,
                      SetScreensToOff=function() assert(closed); fmv=false end}
                  end
                """)
                lua.execute(bridge)
                lua.execute("""
                  local co = coroutine.create(function() DoRoundIntroduction('PointStealer', 17) end)
                  while coroutine.status(co)~='dead' do
                    assert(coroutine.resume(co))
                    tick=tick+1
                    assert(tick<50)
                  end
                  assert(DoRoundIntroduction==original and not fmv)
                  assert(closed or mode=='missing')
                  if mode=='play' then
                    assert(brief==1 and fallback==0 and ready and resumed and tick==4)
                  else
                    assert(brief==0 and fallback==1)
                  end
                """)

    def test_quiz_tv_discs_with_and_without_recordings(self):
        src = Path(__file__).resolve().parents[1] / "port"
        shared = re.search(r'(local function playBumper.*?)-- section', round_source(), re.S)[1]
        adapter = re.search(r'(local function playQuizTvIntro.*?)-- section', round_source(), re.S)[1]
        for suffix, name in (("ATA", "AllThatApply"), ("PS", "PointStealer")):
            for media, movie in ((True, None), (False, None), (False, "BCL-MX_custom.sdi")):
                with self.subTest(name=name, media=media, movie=movie):
                    lua = LuaRuntime()
                    lua.globals().suffix = suffix
                    lua.globals().expected = name
                    lua.globals().withMedia = media
                    lua.globals().ownMovie = movie
                    lua.execute("""
                      local function noop() end
                      titleKey, themes, time = "BC150_" .. expected, {}, 0
                      locale = "pt-BR"
                      function IncludeScript(key, value, elapsed, title)
                        if key == "@buzz-port/disc" then
                          if value ~= "" then
                            assert(title == "localized")
                            if withMedia or ownMovie then assert(elapsed == false)
                            else assert(elapsed == locale) end
                          end
                          assert(value == expected or value == "")
                          borrowed = value ~= ""
                          return true
                        elseif key == "@buzz-port/caption" then
                          assert(borrowed and (value == "localized" or value == ""))
                          caption = value
                          return true
                        end
                      end
                      RoundBumperOverlays = {Rounds={default={FastestFingerFirst={}}}}
                      RoundBumpers = {Initialise=function(_,_,k) assert(k == titleKey) end,
                        StartRoundBumper=noop, ResetBumpers=noop, EndRoundBumpers=function() ended=true end}
                      SetTheme = {BrandingPanels={Add=noop,Remove=noop},SetNewTheme=noop}
                      Scene3d = {RemoveModelFromGroup=noop}
                      Icon = {SetCurrentScene2d=noop}
                      Mix_Studio = {SetCamera=noop}
                      ModelAnimation = {StartAnimation=noop}
                      Text = {GetTextFromNamedString=function(k) assert(k == titleKey); return "localized" end}
                      Video = {SetScreensToFmv=error, SetScreensToOff=error,
                        OpenStreamLocalised=function(i,m) assert(m==(ownMovie or "BQC-MX_Default_"..suffix..".sdi")); opened=true end,
                        PlayStream=noop, IsStreamDisplaying=function() return true end,
                        IsStreamPlaying=function() return time < 3 end, IsStreamErrored=noop,
                        CloseStream=function() closed=true end}
                      function GetTimeNow() return time end
                      function GetTimeDifferenceSecondsNow(t) return time-t end
                      WaitSeconds, DoRoundIntroduction, ResumePauseMenuOverUnsafePeriod = noop, error, noop
                      function DoBriefRoundIntroduction() assert(ended); brief=true end
                      CameraAngles={InitCameraAngles=noop}
                    """)
                    lua.execute(shared + "\n" + adapter)
                    lua.execute("""
                      local co = coroutine.create(function() DoRoundIntroduction(expected) end)
                      while coroutine.status(co) ~= "dead" do
                        assert(coroutine.resume(co))
                        time=time+1
                        assert(time<10)
                      end
                      assert(time>=6 and not borrowed and caption=="" and brief)
                      assert((opened and closed or false) == (withMedia or ownMovie ~= nil))
                    """)

    def test_round_tabs_replace_cached_question_and_answer_text(self):
        source = round_source()
        chunks = sections(source)
        for mode in ("AllThatApply", "TopRank", "HigherLower", "FactOrFiction",
                     "Globetrotter", "Rollover", "PicturePerfect", "Virus", "PointStealer"):
            with self.subTest(mode=mode):
                lua = LuaRuntime()
                lua.globals().mode = mode
                lua.execute(chunks["builtinPrelude"] + chunks["builtinDispatch"] + chunks["classicScript"] + "\nend")
                lua.execute("""
                  local question, answers = 'Mammals?', {'Bat','Dolphin','Penguin','Shark'}
                  local caption, bars, refreshes = 'Italian flag?', {'A','B'}, 0
                  Text = {
                    GetTextFromNamedString=function(key) return key end,
                    DEBUGGetQuestionText=function() return question end,
                    DEBUGGetAnswerText=function(i) return answers[i] end
                  }
                  function GetNumberOfAnswers() return #answers end
                  local function native(flag) assert(flag=='fallback'); return 42 end
                  function IncludeScript(name)
                    if name~='reload' then return end
                    QuestionTabSupport = {
                      PrepareQuestion=native,
                      PrepareQuestionTabWithTextString=function(s) caption=s end
                    }
                    AnswerBarSupport = {
                      PrepareAnswers=native,
                      PrepareAnswerBarsWithTextString=function(items)
                        bars=items
                        refreshes=refreshes+1
                      end
                    }
                  end
                  IncludeScript('reload')
                  BuzzStartRound(mode,'title',nil,nil,nil,false,'pl')
                  local function check()
                    IncludeScript('again')
                    QuestionTabSupport.PrepareQuestion()
                    AnswerBarSupport.PrepareAnswers()
                    assert(caption==question and #bars==#answers)
                    for i,answer in ipairs(answers) do
                      local prefix=(mode=='TopRank' or mode=='AllThatApply') and '['..i..']  ' or ''
                      assert(bars[i]==prefix..answer)
                    end
                  end
                  check()
                  IncludeScript('reload')
                  question, answers = 'Planets?', {'Mars','Venus','Mercury','Earth'}
                  check()
                  question, answers = 'True?', {'Yes','No'}
                  check()
                  assert(refreshes==3)
                  question, answers = '', {'A',''}
                  assert(QuestionTabSupport.PrepareQuestion('fallback')==42)
                  assert(AnswerBarSupport.PrepareAnswers('fallback')==42)
                  assert(refreshes==3)
                  if mode=='HigherLower' then
                    answers={'A','B'}
                    AnswerBarSupport.PrepareAnswers()
                    assert(bars[1]=='Po lewej' and bars[2]=='Po prawej')
                  end
                """)

    def test_multiple_answer_panels_follow_toggles(self):
        source = round_source()
        chunks = sections(source)
        lua = LuaRuntime()
        lua.execute(chunks["builtinPrelude"] + chunks["builtinDispatch"] + chunks["classicScript"] + "\nend")
        lua.execute("""
          local toggles, values, flips = {}, {}, 0
          Text = {GetTextFromNamedString=function() return 'test' end}
          function IncludeScript() end
          function GetNumberOfAnswers() return 4 end
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 2 end
          function HasContestantLeftGame(i) return i==2 end
          function DidContestantPickAnswerButtonX(i,j) assert(i==1);return toggles[j] end
          UI_AvatarInterface={DoBuzzingFlipOn=function(i) assert(i==1); flips=flips+1 end}
          AvatarInteraction={Update_AvatarFaceText=function(i,_,s) assert(i==1);table.insert(values,s) end}
          Wait={ForJudgementEnd_DisplayingAnsweredContestantViewportsAndTimes=function(tick)
            tick()
            toggles[3]=true; tick(); tick()
            toggles[1]=true; tick()
            toggles[3]=nil; tick()
            toggles[1]=nil; tick()
          end}
          BuzzStartRound('AllThatApply','title')
          Wait.ForJudgementEnd_DisplayingTimesForTopRank()
          assert(flips==1 and table.concat(values,'|')=='3|1, 3|1|-')
        """)

    def test_picture_results_delegate_to_the_title_only_on_a_steal(self):
        source = round_source()
        bridge = re.search(r"(local function stealPoints.*?)-- One press", source, re.S)[1]
        lua = LuaRuntime()
        lua.execute("""
          steals, reveals, analyses = 0, 0, 0
          refreshes = 0
          UI_AvatarInterface = {SynchronizeAllScores=function()
            assert(not visible and steals == refreshes + 1)
            refreshes = refreshes + 1
          end}
          function ShowResultsScreen(show) reveals = reveals + 1; return show end
          function IncludeScript(name)
            assert(name=='QuizSupportCode_PointStealer')
            PointStealer = {
              DoPointStealingInterfaceFlashFloorLightInSeatOrder=function(p) assert(p==2) end,
              DisplayQuestionBarWithPointStealingText=function(p) assert(p==2); visible=true end,
              RunPointStealingJudgement=function(seat, speech)
                assert(seat==4 and speech==nil and disabled and visible); steals=steals+1
              end,
              HideQuestionBarWithPointStealingText=function() visible=false end,
              turnOffSpecificRiserFloor=function(p) assert(p==1) end}
          end
          function GetActiveContestantIndex() return target end
          function GetContestantTotalPointsForGame(p) return totals[p] end
          function GetContestantIterationScore(p) return scores[p] end
          function SetContestantIterationScore(p,n)
            assert(scores[p]==0)
            scores[p]=n
            totals[p]=totals[p]+n
          end
          function HasContestantLeftGame() return false end
          function UI_AvatarInterface.DoStealingSequence(a,b)
            assert(a==2 and b==1 and scores[a]==-scores[b])
          end
          function UI_AvatarInterface.UpdateRankings() end
          function GetContestantSeatIndex(p) return p==2 and 4 or 2 end
          function GetContestantName(i) return 'Player '..i end
          AnswerBarSupport={
            PrepareAnswerBarsWithTextString=function(t) assert(table.concat(t,',')=='-,Player 1,-,-') end,
            PresentCustomAnswers=function(_,n) assert(visible and n==4) end,
            WithdrawCustomAnswers=function(_,n) assert(visible and n==4) end}
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 2 end
          function DisableTauntingForAllContestants() disabled=true end
          function EnableTauntingForAllContestants() disabled=false end
          function ReAnalyseIterationForComments() analyses=analyses+1 end
        """)
        lua.execute("function react(event) end\n" + bridge + """
          function SetActiveContestantIndex(i) assert(i==2) end
          stealPoints(nil)
          assert(steals==0 and refreshes==0)
          target,totals,scores=1,{100,200},{0,0}
          stealPoints(2)
          assert(steals==1 and refreshes==1 and not disabled)
          assert(totals[1]==0 and totals[2]==300)
          totals,scores={800,100},{0,0}
          stealPoints(2)
          assert(totals[1]==500 and totals[2]==400)
          -- If the guest already awarded a transfer, don't score twice.
          stealPoints(2)
          assert(totals[1]==500 and totals[2]==400)
          target,scores=2,{0,0}
          stealPoints(2)
          assert(totals[1]==500 and totals[2]==400)
        """)

    def test_rival_picker_every_pair_and_disconnected_players(self):
        source = round_source()
        picker = source[source.index("chooseRival=function"):source.index("local function chooseVirusTarget")]
        LuaRuntime().execute(picker + """
          local live,buttons
          function roster() return live end
          function HasContestantLeftGame(i) return false end
          function GetContestantName(i) return 'P'..i end
          function choose(i,names,header)
            assert(i==header and #names>=2 and #names<=4)
            local key=table.remove(buttons,1)
            assert(names[key])
            return key
          end
          for n=2,8 do
            live={}
            for i=1,n do live[i]=i end
            for giver=1,n do
              for target=1,n do
                if giver~=target then
                  local index=target>giver and target-1 or target
                  buttons=n<=5 and {index} or {math.ceil(index/2),1+(index-1)%2}
                  assert(chooseRival(giver,giver)==target)
                end
              end
            end
          end
          live={1,3,5,7,8}
          buttons={4}
          assert(chooseRival(5,5)==8)
        """)

    def test_eighth_player_steals_from_a_pair_and_a_singleton(self):
        source = round_source()
        transfer = source[source.index("local chooseRival"):source.index("-- One press")]
        picker = source[source.index("chooseRival=function"):source.index("local function chooseVirusTarget")]
        LuaRuntime().execute(CLOCK_API + transfer + picker + """
          PointStealer = {} -- No four-seat judgement or floor lights in this game.
          local totals, scores, buttons, panels
          function roster() return {1,2,3,4,5,6,7,8} end
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 8 end
          function HasContestantLeftGame() return false end
          function SetActiveContestantIndex(i) assert(i==8) end
          function DisableTauntingForAllContestants() end
          function EnableTauntingForAllContestants() end
          function GetContestantName(i) return 'P'..i end
          Names={GetContestantSpecificText=function(i) return 'Pick for P'..i end}
          function choose(i,options,prompt)
            local key=table.remove(buttons,1)
            assert(i==8 and prompt=='Pick for P8' and options[key])
            return key
          end
          function GetContestantTotalPointsForGame(i) return totals[i] end
          function GetContestantIterationScore(i) return scores[i] or 0 end
          function SetContestantIterationScore(i,n)
            assert(not scores[i])
            scores[i]=n
            totals[i]=totals[i]+n
          end
          function WaitSeconds() end
          function closePanel(i) assert(panels[i]) end
          UI_AvatarInterface={
            DoBuzzingFlipOn=function(i,n,sign) panels[i]=sign..n end,
            SynchronizeAllScores=function() end, UpdateRankings=function() end
          }
          totals,scores,buttons,panels={[8]=250,[6]=250,[7]=500},{},{3,2},{}
          stealPoints(8)
          assert(#buttons==0 and totals[6]==0 and totals[8]==500)
          assert(panels[6]=='-250' and panels[8]=='+250')
          scores,buttons,panels={},{4},{}
          stealPoints(8)
          assert(#buttons==0 and totals[7]==200 and totals[8]==800)
          assert(panels[7]=='-300' and panels[8]=='+300')
        """)

    def test_rollover_seats_all_eight_before_repeating(self):
        src = round_source()
        script = src[src.index("local pilot, pot"):src.index("local function edges")]
        LuaRuntime().execute(script + """
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 8 end
          function HasContestantLeftGame() return false end
          function GetContestantTotalPointsForGame(i) return 100*(9-i) end
          for i=8,1,-1 do assert(nextSeat()==i) end
          assert(nextSeat()==8)
        """)

    def test_picture_trivia_finishes_text_after_tab_opens(self):
        source = round_source()
        card = source[source.index("local function presentCard("):source.index("local location,automaticPrompt")]
        LuaRuntime().execute(card + """
          local title,visible,opening
          QuestionTabSupport={
            PrepareQuestionTabWithTextString=function(s) title=s end,
            PresentQuestionTabWithNamedText=function() opening=true end,
            ForceShowContentsOfQuestionTab=function() visible=title end
          }
          AnswerBarSupport={PrepareAnswerBarsWithTextString=function() end, PresentCustomAnswers=function() end}
          function WaitSeconds(seconds)
            -- The native entry animation can restart the teletype.
            if opening and seconds>=0.25 then
              opening=false
              visible=string.sub(title,1,5)
            end
          end
          for _,question in ipairs({'Ile to 4 + 2?', 'Ile to 10 + 2?'}) do
            presentCard(question,{'A','B','C','D'})
            assert(not opening and visible==question)
          end
        """)

    def test_choice_and_reveal_scoring(self):
        source = round_source()
        script = CLOCK_API + clock_helpers(source) + source[source.index("local pilot, pot"):source.index("function RunIteration()")]
        lua = LuaRuntime()
        lua.execute(script + """
          local function noop() end
          UI_AvatarInterface={DoBuzzingFlipOn=noop,DoBuzzingFlipOff=noop,
                              SynchronizeAllScores=noop,UpdateRankings=noop}
          BuzzerSounds={SetToNoButtons=noop,SetToAllButtons=noop,SetToAnswerButtonsOnly=noop}
          Text={RemoveText=noop,SetTextString=noop,DEBUGGetAnswerText=tostring}
          local active,prepared,bars,menu
          local function prepare(title)
            assert(not active and not bars, 'two question sets')
            if mode=="Rollover" and not menu then menu=title end
            prepared=title
          end
          local function display()
            assert(prepared and not active)
            active,prepared=prepared,nil
          end
          local function showAnswers(_,n)
            assert(active and not bars)
            bars=n or 4
          end
          LoadQuestionSpeech=noop
          HasTeletypeQuestionTextFinished=function() return true end
          QuestionTabSupport={
            PrepareQuestionTabWithTextString=prepare,
            PrepareQuestion=function() prepare('image') end,
            PresentQuestionTabWithNamedText=display,
            PresentQuestion=function(_,teletype) assert(teletype==false);display() end,
            ForceShowContentsOfQuestionTab=noop,
            WithdrawQuestion=function() assert(active);active=nil end}
          AnswerBarSupport={
            PrepareAnswerBarsWithTextString=function(items) assert(prepared and #items<=4) end,
            PrepareAnswers=function() assert(prepared=='image') end,
            PresentCustomAnswers=showAnswers,PresentAnswers=showAnswers,
            CustomHighlightBarXofY=function(i,n) assert(i>=1 and i<=n and bars==n) end,
            WithdrawCustomAnswers=function(_,n) assert(bars==n);bars=nil end}
          label=noop
          Video={SetNextFrame=function(_,n) frame=n end}
          Wait={ForVideoFrameToBeShown=function(n) assert(frame==n) end}
          WaitSeconds=noop
          IncludeScript=function() return true end
          function GetCurrentRoundPackageInfo() return 'CITIES' end
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 2 end
          function HasContestantLeftGame() return false end
          function GetContestantTotalPointsForGame(i) return i*100 end
          function SetContestantIterationScore(i,n) scores[i]=n end
          GetContestantName=tostring
          GetCorrectAnswerIndex=function() return 3 end
          math.random=function(n) return n end
          titleText='test'
          solutions={cities={{'Berlin','?','a','b','c','d',2}}}
          local tick,events
          function GetTimeNow() return tick end
          function GetTimeDifferenceSecondsNow(t) return (tick-t)/10 end
          function IsButtonPressed(i,b) return events[tick] and events[tick][i+1]==b or false end
          local function run(fn,presses)
            tick,events,scores=0,presses,{}
            local co=coroutine.create(fn)
            repeat
              local ok,msg=coroutine.resume(co,100)
              assert(ok,msg)
              tick=tick+1
              assert(tick<1500)
            until coroutine.status(co)=='dead'
          end
          mode='Globetrotter'
          run(function() assert(choose(1,{'A','B'},'City')==2) end,{{2}})
          assert(not active and not bars)
          run(function() assert(choose(1,{'A','B','C'},'City')==1) end,{})
          assert(not active and not bars)
          locale='pl'
          function GetContestantSeatIndex(id) return id+1 end
          local audio={}
          local flights,choices,shown=0,0,false
          local refreshes=0
          local draw=drawWorld
          local planes,meshes,flags=0,0,0
          drawWorld=function(time,from,to,options)
            shown=to~=nil
            if time==-1 and shown and not clock then refreshes=refreshes+1 end
            if time==0 and shown then
              assert(not clock)
              flights=flights+1
              if flights==1 then assert(not from and to=='Berlin')
              else assert(from=='Berlin' and to=='Tokyo') end
            elseif time==-2 then
              assert(clock and clock.limit==15 and #options==2)
              choices=choices+1
            end
            return draw(time,from,to,options)
          end
          IncludeScript=function(name,id,op,key,...)
            if name=='@buzz-port/audio' then
              if op=='speaking' then return tick<63 end
              if op=='effect' then return end
              table.insert(audio,op=='speech' and key:sub(4) or op=='music' and 'flight' or op)
              return
            end
            assert(name=='@buzz-port/scene')
            if op=='anchor' then
              if key=='Berlin' then return 1,0,0,1 end
              return 2,1,0,0
            end
            if op=='mesh' then meshes=meshes+1 end
            if op=='triangle' then planes=planes+1 end
            if op=='sprite' then flags=flags+1 end
            return true
          end
          run(choiceTurn,{[26]={1,2}})
          assert(scores[1]==0 and scores[2]==200 and pilot==2)
          assert(#clocks==3 and clocks[3].limit==15 and not clock)
          assert(flights==1 and choices==0 and shown)
          assert(refreshes>=8, "overlay expired while revealing the answer and scores")
          deck={{'Berlin','?','a','b','c','d',2},{'Rome','?','a','b','c','d',2},
                {'Tokyo','?','a','b','c','d',2}}
          run(choiceTurn,{{1,2}})
          assert(#clocks==5 and clocks[4].limit==15 and clocks[5].limit==15)
          assert(not clock and clocks[5].remaining<1)
          assert(location=='Tokyo' and flights==2 and choices==1 and shown and not pilot)
          assert(table.concat(audio,',')=='358601,358800,flight,stop')
          audio={}
          run(function() choose(1,{'A','B'},'City') end,{})
          assert(table.concat(audio,',')=='358600,358700')
          audio={}
          location='Berlin'
          run(function() travel('Tokyo',automaticPrompt) end,{[7]={0}})
          assert(tick==8 and table.concat(audio,',')=='flight,388800,stop')
          location='Berlin'
          run(function() travel('Tokyo','388400') end,{})
          assert(tick==64 and meshes>0 and planes>0 and flags>0)
          drawWorld=draw
          -- No correct answer: automatic travel, even without an overlay.
          IncludeScript=function(name,from,to,time)
            assert(time~=-2)
            return false
          end
          run(choiceTurn,{{1,2}})
          assert(location=='Berlin' and pilot==2)
          deck={{'Berlin','?','a','b','c','d',2}}
          run(choiceTurn,{{2,2}})
          assert(not pilot and automaticPrompt=='388400' and scores[1]==200 and scores[2]==200)
          run(choiceTurn,{{1,1}})
          assert(not pilot and automaticPrompt=='388900')
          run(choiceTurn,{})
          assert(not pilot and automaticPrompt=='388800')
          run(choiceTurn,{{2},{1,2}})
          assert(pilot==1 and not automaticPrompt)
          deck,location,pilot={},nil,nil
          seats={}
          mode='Rollover'
          deck={{'Rome','?','a','b','c','d',2},{'Berlin','?','a','b','c','d',2}}
          run(choiceTurn,{{1,2},{},{1,2}})
          assert(menu=='1 — Wybierz kategorię     test: 200')
          assert(pot==200 and scores[1]==0 and scores[2]==nil)
          assert(not clock and clocks[#clocks-1].limit==8 and clocks[#clocks].limit==15)
          run(choiceTurn,{{1,2}})
          assert(pot==0 and scores[2]==400)
          mode='Virus'
          -- A slow decoder must not subtract points after the correct input.
          local waitFrame=Wait.ForVideoFrameToBeShown
          Wait.ForVideoFrameToBeShown=function(n) waitFrame(n);tick=tick+30 end
          local function virusTurnWithTarget(base)
            local target=chooseVirusTarget()
            presentCard()
            virusTurn(base,target)
            withdrawCard(4)
          end
          pilot=1
          local icons={}
          AvatarInteraction.Update_AvatarFaceIcon=function(i,_,name) table.insert(icons,name) end
          run(virusTurnWithTarget,{{3,1},{3,3}})
          assert(table.concat(icons,',')=='BZ3_GUI_Cross,BZ3_GUI_Tick')
          assert(scores[1]==nil and scores[2]==125 and frame==112)
          run(virusTurnWithTarget,{})
          assert(scores[1]==-100 and frame==112)
          assert(icons[3]=='BZ3_GUI_Cross')
          assert(not clock and clocks[#clocks].limit==12 and clocks[#clocks].remaining<1)
          run(virusTurnWithTarget,{{0,1},{0,2},{0,4},{0,3}})
          assert(scores[2]==-25 and icons[#icons]=='BZ3_GUI_TickSlow')
          Wait.ForVideoFrameToBeShown=waitFrame
          mode='PicturePerfect'
          local originalWait=WaitSeconds
          local originalForce=QuestionTabSupport.ForceShowContentsOfQuestionTab
          local ready,shown=false,false
          WaitSeconds=function(t) ready=t>=0.3 end
          QuestionTabSupport.ForceShowContentsOfQuestionTab=function() assert(ready);shown=true end
          QuestionTabSupport.PrepareQuestion()
          presentCurrentQuestion(nil)
          assert(shown)
          QuestionTabSupport.WithdrawQuestion()
          WaitSeconds=originalWait
          QuestionTabSupport.ForceShowContentsOfQuestionTab=originalForce
          -- Same-frame buzzers use the draw, not controller iteration order.
          local random=math.random
          math.random=function(n) if n==2 and clock and clock.limit==4 then return 1 end return n end
          run(tileTurn,{{2,2},{0,0},{1,3}})
          assert(scores[2]==700 and scores[1]==200)
          withdrawCard(4)
          math.random=random
          run(tileTurn,{{2,2},{0,1},{3,1}})
          assert(not clock and clocks[#clocks].limit==4 and clocks[#clocks].reset==5)
          assert(scores[1]==700 and scores[2]==200 and frame==112)
          assert(active=='image')
          withdrawCard(4)
          -- Skip the first chance to solve, then return to the picture.
          run(tileTurn,{[1]={2,2},[42]={2,2},[43]={1,0},[44]={1,3}})
          assert(active=='image' and scores[2]==900)
          withdrawCard(4)
          -- A full sequence of timed-out trivia cards still opens the final guess.
          run(tileTurn,{})
          assert(not clock and clocks[#clocks].limit==6)
          assert(active=='image' and bars==4 and frame==112)
          assert(scores[1]==0 and scores[2]==0)
        """)

    def test_choice_card_media_is_independent_of_cached_question(self):
        source = round_source()
        script = source[source.index("local function startCardMedia"):source.index("local function settle")]
        lua = LuaRuntime()
        lua.execute(CLOCK_API + clock_helpers(source) + """
          local location='IT'
          local function noop() end
          local video,song,visible,frame,clockTime
          local function globe(t) visible=t==-1 end
          local function presentCard() clockTime=0 end
          local function withdrawCard() assert(not clock) end
          local function edges() return function() return true end end
          function GetTimeNow() return 0 end
          function GetTimeDifferenceSecondsNow() return clockTime end
          function WaitSeconds() end
          math.random=function(n) return n end
          BuzzerSounds={SetToAnswerButtonsOnly=noop,SetToNoButtons=noop}
          AnswerBarSupport={CustomHighlightBarXofY=noop}
          Video={ClearVideoTexture=noop,MapStreamToTexture=noop,PlayStream=noop,
                 SetNextFrame=function(_,n) frame=n end}
          AssetPresentation={
            GetPictureVideoFilename=function() return 'pics001' end,
            SetWantedQuestionVideoName_Internal=function(name) assert(not video);video=name end,
            OpenChangeOrCloseQuestionVideoAsNecessary_Internal=noop,
            CloseQuestionVideo=function() video=nil;frame=nil end}
          assetStrategyPicture={PreQuestionSpeechPresentation=function()
            assert(video=='pics001' and frame==assetStrategyPicture.StaticPictureFrameIndex)
          end}
          assetStrategyVideo={PostQuestionSpeechPresentation=noop,Closedown=noop}
          Audio={CacheSongClipSource=function(name) assert(not song);song=name;return name end}
          assetStrategyWave={PostQuestionSpeechPresentation=noop,Closedown=function() song=nil end}
          transitionStrategyPictureToNull={TransitOut=function() assert(frame) end}
          transitionStrategyVideoToNull={TransitOut=function() assert(video and not frame) end}
          Animation={GetDuration=function() return 0.3 end}
        """ + script + """
          local function run(q,expectedVideo,expectedSong,expectedFrame)
            visible=false
            local task=coroutine.create(function() playCard(q,{1},'test',15) end)
            assert(coroutine.resume(task))
            assert(video==expectedVideo and song==expectedSong and frame==expectedFrame)
            assert(visible==(location~=nil and not video))
            assert(coroutine.resume(task))
            assert(coroutine.status(task)=='dead' and not clock and not video and not song)
          end
          local picture={'JP','same','a','b','c','d',1,26}
          local clip={'IT','same','a','b','c','d',1,0,'1653832224'}
          local music={'DE','same','a','b','c','d',1,0,nil,'18299552'}
          local old={'PL','same','a','b','c','d',1}
          run(clip,'1653832224')
          run(picture,'pics001',nil,26)
          run(music,nil,'18299552.rsf')
          run(old)
          location=nil
          run(music,nil,'18299552.rsf')
          run(clip,'1653832224')
          picture[10]='18299552'
          run(picture,'pics001','18299552.rsf',26)
          run(old)
        """)

    def test_choice_round_returns_podiums_before_the_native_summary(self):
        source = round_source()
        script = source[source.index("local choiceRound ="):source.index("function startScript()")]
        for mode in ("Globetrotter", "Rollover"):
            lua = LuaRuntime()
            lua.globals().mode = mode
            lua.execute(script + """
              local function noop() end
              traceScore=noop
              local events={}
              local function event(key) return function() table.insert(events,key) end end
              Host={DisableIdling=noop,SetToDefaultPosition=noop,RotateStageOut=event('stage')}
              Mix_Studio={RotatePodiumsToFaceAudience=event('podiums')}
              CameraAngles={SetAssetCameras=event('camera'),ReturnFromAssetCamera=event('return')}
              OpenIteration,SetQuestionForCurrentIteration=noop,noop
              CloseIteration=event('close')
              function GetRoundIterationNumber() return 2 end
              function IsLastRoundIteration() return last end
              CacheQuestionForNextIteration=event('cache')
              choiceTurn=event('card')
              rotated=true
              RunIteration()
              assert(rotated and table.concat(events,',')=='camera,card,cache,close')
              last=true
              RunIteration()
              assert(not rotated and table.concat(events,',')==
                'camera,card,cache,close,camera,card,podiums,stage,return,close')
            """)

    def test_picture_cycle_locks_misses_and_accepts_one_buzzer(self):
        source = round_source()
        script = CLOCK_API + clock_helpers(source) + re.search(r"(local function pictureQuiz.*?)local function judge", source, re.S)[1]
        lua = LuaRuntime()
        lua.execute(script + """
          local function noop() end
          UI_AvatarInterface = {DoBuzzingFlipOn=noop, DoBuzzingFlipOff=noop}
          BuzzerSounds = {SetToNoButtons=noop,SetToAllButtons=noop}
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 2 end
          function HasContestantLeftGame() return false end
          function GetCorrectAnswerIndex() return 2 end
          math.random=function() return 1 end
          Video={SetNextFrame=function(stream,f) assert(stream==0) frame=f end,
                 GetCurrentFrame=function() return frame end}
          Wait={ForVideoFrameToBeShown=function(n) assert(n==frame) end}
          assetStrategyPicture={PreQuestionSpeechPresentation=noop}
          WaitSeconds=noop
          function GetTimeNow() return now end
          function GetTimeDifferenceSecondsNow(t) return now-t end
          function IsButtonPressed(i,b)
            assert(b==0)
            return i==0 and now==1 or now==3
          end
          now=0
          local play=coroutine.create(function() winner=pictureQuiz(0,51) end)
          while coroutine.status(play) ~= 'dead' do
            assert(coroutine.resume(play))
            now=now+1
            assert(now<25)
          end
          assert(winner==2 and frame==53 and not clock and clocks[1].limit==14.4)
          for _,size in ipairs({2,4,8}) do
            GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers=function() return size end
            IsButtonPressed=function(i,b) return now==1 end
            GetCorrectAnswerIndex=function() return 1 end
            for pick=1,size do
              local draws=0
              math.random=function(n)
                draws=draws+1
                if draws==1 then return 1 end -- first picture
                assert(draws==n)
                return n==pick and 1 or n
              end
              now=0
              local co=coroutine.create(function() winner=pictureQuiz(0,51) end)
              assert(coroutine.resume(co))
              now=1
              assert(coroutine.resume(co))
              assert(winner==pick and draws==size and not clock)
            end
          end
        """)

    def test_virus_prompts_the_active_player(self):
        src = round_source()
        picker = src[src.index("local function chooseVirusTarget"):src.index("local function virusTurn")]
        LuaRuntime().execute(CLOCK_API + picker + """
          function roster() return {1,2,3} end
          function GetContestantName(i) return 'P'..i end
          function HasContestantLeftGame() return false end
          function chooseRival(i,prompt)
            assert(prompt=='P'..i..' - '..expected)
            return i+1
          end
          locale='pl'
          expected='Wybierz, komu przekazujesz wirusa.'
          assert(chooseVirusTarget()==2)
          locale='en-US'
          expected='Choose who gets the virus.'
          assert(chooseVirusTarget()==3)
        """)

    def test_native_answer_faces_and_signed_score(self):
        LuaRuntime().execute(CLOCK_API + clock_helpers(round_source()) + """
          _UI_ScorePanel_ShaderOn='on'
          _UI_ScorePanel_ShaderOff='off'
          _UI_Panel2D_ReactionIcon='clock'
          _UI_Panel2D_TickCross='result'
          local a,icon,shown,color,glow=AvatarInteraction
          a.Show_AvatarFace=function(i,face) shown=face end
          a.Update_AvatarFaceIcon=function(i,face,key) icon=key end
          a.SetTextTransitionColourMorph=function(i,face,c) color=c end
          local cleared=false
          a.DoShaderAnimation=function(i,model,state,instant)
            assert(state=='off' and instant)
            cleared=true
          end
          a.DoColouredGlow_TimeTab_OnIndex=function(i,state,index) glow=state end
          answerFace(1)
          assert(not icon and shown=='clock')
          answerFace(1,true)
          assert(icon=='BZ3_GUI_Tick' and shown=='result')
          answerFace(1,false)
          assert(icon=='BZ3_GUI_Cross')
          scoreLight(1,100)
          assert(color=='Green' and glow=='on')
          scoreLight(1,-100)
          assert(color=='Red' and glow=='off')
          closePanel(1)
          assert(glow=='off' and cleared)
          color=nil
          scoreLight(1,0)
          assert(not color and glow=='off')
        """)

    def test_classic_input_and_scoring(self):
        source = round_source()
        script = sections(source)["classicScript"]
        lua = LuaRuntime()
        lua.execute("""
          local function noop() end
          IncludeScript, startScript = noop, noop
        """ + CLOCK_API + """
          UpdateRankings, WaitSeconds = noop, noop
          UI_AvatarInterface = {SynchronizeAllScores=noop, UpdateRankings=noop,
            DoBuzzingFlipOn=function(i,n,sign)
              assert(sign=='' or (sign=='+' and scores[i]==n))
              panels[i]=n
            end}
          AvatarInteraction.Hide_AvatarBody=function(i) assert(panels[i]); panels[i]=nil end
          AvatarInteraction.Update_AvatarFaceText=function(i,_,s)
            if s=='3-1-2-4' then sawOrder=true end
            if i==2 and s=='2/4' then sawPartial=true end
            panels[i]=s
          end
          BuzzerSounds = {SetToNoButtons=noop,SetToAllButtons=noop}
          Text = {PlaceCustomTextAt=function() return 1 end, RemoveText=noop,
                  SetTextColour=noop, SetTextHorizontalJustification=noop, SetTextString=noop}
          AnswerBarSupport={CustomHighlightBarXofY=function(i,n) assert(i==2 and n==2) end,
            WithdrawCustomAnswers=noop,PresentCustomAnswers=noop,
            PrepareAnswerBarsWithTextString=function(t)
              assert(table.concat(t,',')=='1.  3,2.  1,3.  2,4.  4')
            end}
          QuestionTabSupport={WithdrawQuestion=noop,PresentQuestionTabWithNamedText=noop,
            PrepareQuestionTabWithTextString=function(s) assert(s=='why');noteShown=true end,
            ForceShowContentsOfQuestionTab=noop}
          function IsAnswerCorrect(i) return i==2 end
          function Text.DEBUGGetQuestionText() return "Q" end
          function Text.DEBUGGetAnswerText(i) return tostring(i) end
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 2 end
          function HasContestantLeftGame() return false end
          function GetContestantName(i) return tostring(i) end
          function GetTimeNow() return now end
          function GetTimeDifferenceSecondsNow(t) return now-t end
          function IsButtonPressed(i,b) return input[i+1][now] == b end
          function SetContestantIterationScore(i,v) scores[i]=v end
          function GetShuffledAnswerIndex(i) return ({3,1,2,4})[i] end
          solutions = {Q="why"}
        """)
        lua.execute(LIGHT_API + script + """
          local greens={}
          _UI_ScorePanel_ShaderOn='on'
          _UI_ScorePanel_ShaderOff='off'
          AvatarInteraction.DoColouredGlow_TimeTab_OnIndex=function(i,state)
            if state=='on' then greens[i]=true end
          end
          function run(kind,a,b)
            greens={}
            scores,panels,now,input={},{},0,{a,b}
            local task=coroutine.create(function() judge(kind) end)
            while coroutine.status(task)~="dead" do
              assert(coroutine.resume(task))
              now=now+1
              assert(now<40)
            end
            assert(not clock and clocks[#clocks].limit==(kind=="TopRank" and 30 or 15))
            assert(next(panels)==nil)
          end
          run('TopRank',{3,1,2,4},{3,3,2,1,4})
          assert(sawOrder and sawPartial and scores[1]==250 and scores[2]==100)
          assert(greens[1] and not greens[2])
          run('TopRank',{1,2,4,3},{3,1,2,4})
          assert(scores[1]==0 and not greens[1] and greens[2])
          run('FactOrFiction',{3,2},{})
          assert(noteShown and scores[1]==100 and scores[2]==0)
          for i,points in ipairs({50,75,100,150,50}) do
            run('HigherLower',{2},{i==1 and 1 or 2})
            assert(scores[1]==points)
            assert((scores[2] or 0)==(i==5 and 50 or 0))
          end
        """)

    def test_new_round_environment_unloads_the_actual_preload(self):
        source = (Path(__file__).resolve().parents[1] / "port/frontend_policy.cpp").read_text(encoding="utf-8")
        chunk = re.search(r'round_packages_policy\[\]=R"lua\((.*?)\)lua";', source, re.S)[1]
        remembered = {}

        def state(pack, kind):
            lua = LuaRuntime(unpack_returned_tuples=True)
            env = lua.globals()
            env.pack, env.kind = pack, kind
            env.BuzzRouteTypes = lua.table_from(["AllThatApply","PointStealer","TopRank","FactOrFiction","HigherLower","NameThatTune"])

            def include(name, *args):
                if name == '@buzz-port/remember-round':
                    remembered[args[0]] = args[1]
                elif name == '@buzz-port/recall-round':
                    return remembered.get(args[0], '')
                else:
                    self.assertEqual(name, 'Generated/BuzzRoutes0150')
                    lua.execute("lookups=lookups+1; BuzzPackRoundFiles={['pack0150/subject']="
                                "{AllThatApply='multi',PointStealer='pics',TopRank='t',FactOrFiction='f',HigherLower='h',NameThatTune='subject'}}")

            env.IncludeScript = include
            lua.execute("""
              lookups=0
              function GetCurrentRoundPackageInfo() return 'subject', pack end
              GetNextRoundPackageInfo=GetCurrentRoundPackageInfo
              function GetNextRoundName() return kind end
              function GetCurrentRoundName() error('not a reliable unload identity') end
            """)
            lua.execute(chunk)
            lua.execute('original=GetCurrentRoundPackageInfo')
            lua.execute(chunk)
            lua.execute('assert(original==GetCurrentRoundPackageInfo)')
            return env

        first = state('PACK0150', 'AllThatApply')
        for _ in range(2):
            self.assertEqual(first.GetNextRoundPackageInfo(1), ('multi', 'PACK0150'))
        self.assertEqual(first.lookups, 1)
        second = state('PACK0150', 'PointStealer')
        self.assertEqual(second.GetCurrentRoundPackageInfo(1), ('multi', 'PACK0150'))
        self.assertEqual(second.GetNextRoundPackageInfo(1), ('pics', 'PACK0150'))
        third = state('PACK0150', 'PointBuilder')
        self.assertEqual(third.GetCurrentRoundPackageInfo(1), ('pics', 'PACK0150'))
        self.assertEqual(third.GetNextRoundPackageInfo(1), ('subject', 'PACK0150'))
        self.assertEqual(third.GetCurrentRoundPackageInfo(1), ('subject', 'PACK0150'))
        for kind, file in [('TopRank', 't'), ('FactOrFiction', 'f'), ('HigherLower', 'h')]:
            loading = state('PACK0150', kind)
            self.assertEqual(loading.GetNextRoundPackageInfo(1), (file, 'PACK0150'))
            unloading = state('PACK0150', 'PointBuilder')
            self.assertEqual(unloading.GetCurrentRoundPackageInfo(1), (file, 'PACK0150'))
        shared = state('PACK0150', 'NameThatTune')
        self.assertEqual(shared.GetNextRoundPackageInfo(1), ('subject', 'PACK0150'))
        self.assertEqual(remembered['pack0150/subject'], 'NameThatTune')
        stock = state('PACK0100', 'PointBuilder')
        self.assertEqual(stock.GetNextRoundPackageInfo(1), ('subject', 'PACK0100'))
        self.assertEqual(stock.lookups, 0)


if __name__ == "__main__":
    unittest.main()
