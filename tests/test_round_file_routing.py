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


@unittest.skipUnless(LuaRuntime, "requires the optional lupa.lua51 test runtime")
class RoundFileRoutingTest(unittest.TestCase):
    def test_pack_ticket_changes_only_the_selected_mixed_pack_design(self):
        source = (Path(__file__).resolve().parents[1] / "port/frontend_policy.cpp").read_text()
        chunk = re.search(r'pack_design_policy\[\]=R"lua\((.*?)\)lua";', source, re.S)[1]
        lua = LuaRuntime()
        lua.execute("Menu={Callbacks={SetGameLaunch=function(item,args,x) return args[1],args[2],args[3],x end}}")
        lua.execute(chunk)
        lua.execute("wrapped=Menu.Callbacks.SetGameLaunch")
        lua.execute(chunk)
        lua.execute("assert(wrapped==Menu.Callbacks.SetGameLaunch)")
        lua.execute("""
            local launch = Menu.Callbacks.SetGameLaunch
            for _, game in ipairs({'p150QtvPackGame4p', 'p151QtvPackGame4p', 'p150PackGame4p',
                                   'AllPacksGame4p', 'p150QtvPackGame8p'}) do
                local args = {'GAMEPLAN_PACK_4P', game, false}
                local plan, actual, flag, extra = launch(1,args,true)
                local n = string.match(game,'^p(%d+)QtvPackGame4p$')
                assert(plan == (n and ('GAMEPLAN_BUZZ_QTV_'..n) or args[1]))
                assert(actual==game and flag==false and extra and args[1]=='GAMEPLAN_PACK_4P')
                args[1]='GAMEPLAN_SOFA_SOFA'
                assert(launch(1,args)==args[1])
            end
        """)
        lua.execute("Menu.Callbacks.SetGameLaunch=function(_,args) return args[1] end")
        lua.execute(chunk)
        lua.execute("assert(Menu.Callbacks.SetGameLaunch(1,{'GAMEPLAN_PACK_4P','p152QtvPackGame4p'})=='GAMEPLAN_BUZZ_QTV_152')")

    def test_quiz_tv_intro_plays_once_and_falls_back_on_error_or_timeout(self):
        source = (Path(__file__).resolve().parents[1] / "studio/src/pack_builder.cpp").read_text(encoding="utf-8")
        bridge = re.search(r'(local function playQuizTvIntro.*?)[)]lua"', source, re.S)[1]
        for mode in ("play", "error", "timeout", "missing", "stalled"):
            with self.subTest(mode=mode):
                lua = LuaRuntime()
                lua.globals().mode = mode
                lua.execute("""
                  themes = {p150_music='music'}
                  suffix = 'PS'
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

    def test_picture_results_delegate_to_the_title_only_on_a_steal(self):
        source = (Path(__file__).resolve().parents[1] / "studio/src/pack_builder.cpp").read_text(encoding="utf-8")
        bridge = re.search(r"(  if ShowResultsScreen and .*?)\n  -- QW has SetNextFrame", source, re.S)[1]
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
          function GetActiveContestantIndex() return 2 end
          function GetContestantSeatIndex(p) assert(p==2); return 4 end
          function GetNumberOfContestantsCurrentlyPlayingIncludingLeftPlayers() return 2 end
          function DisableTauntingForAllContestants() disabled=true end
          function EnableTauntingForAllContestants() disabled=false end
          function ReAnalyseIterationForComments() analyses=analyses+1 end
        """)
        lua.execute(bridge)
        lua.execute(bridge)
        lua.execute("""
          assert(not ShowResultsScreen(false, false) and steals==0 and reveals==1 and refreshes==0)
          assert(ShowResultsScreen(true, true) and steals==1 and analyses==1 and reveals==2 and not disabled)
          ShowResultsScreen=function() return 'reloaded' end
        """)
        lua.execute(bridge)
        lua.execute("assert(ShowResultsScreen(true,true)=='reloaded' and steals==2 and analyses==2 and refreshes==2)")

    def test_picture_flip_commits_or_cancels_the_queued_answer(self):
        source = (Path(__file__).resolve().parents[1] / "studio/src/pack_builder.cpp").read_text(encoding="utf-8")
        flip = re.search(r"(  if Video and Video\.SetNextFrame .*?)\n\)lua\"", source, re.S)[1]
        lua = LuaRuntime()
        lua.execute("frames={}; Video={SetNextFrame=function(_,n) table.insert(frames,n) end}")
        lua.execute(flip)
        lua.execute(flip)  # repeated IncludeScript must not nest the handler
        lua.execute("""
          Video.SetNextFrame(0,1)
          Video.EnableManualFlip(0); Video.SetNextFrame(0,4)
          assert(#frames==1)
          Video.DoManualFlip(0); assert(#frames==2 and frames[2]==4)
          Video.EnableManualFlip(0); Video.SetNextFrame(0,2)
          Video.DoManualFlipWithoutBufferSwap(0); assert(#frames==2)
          Video.SetNextFrame(0,3); assert(#frames==3 and frames[3]==3)
        """)

    def test_new_round_environment_unloads_the_actual_preload(self):
        source = (Path(__file__).resolve().parents[1] / "port/frontend_policy.cpp").read_text()
        chunk = re.search(r'round_packages_policy\[\]=R"lua\((.*?)\)lua";', source, re.S)[1]
        remembered = {}

        def state(pack, kind):
            lua = LuaRuntime(unpack_returned_tuples=True)
            env = lua.globals()
            env.pack, env.kind = pack, kind

            def include(name, *args):
                if name == '@buzz-port/remember-round':
                    remembered[args[0]] = args[1]
                elif name == '@buzz-port/recall-round':
                    return remembered.get(args[0], '')
                else:
                    self.assertEqual(name, 'Generated/BuzzRoutes0150')
                    lua.execute("lookups=lookups+1; BuzzPackRoundFiles={['pack0150/subject']="
                                "{AllThatApply='multi',PointStealer='pics'}}")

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
        stock = state('PACK0100', 'PointBuilder')
        self.assertEqual(stock.GetNextRoundPackageInfo(1), ('subject', 'PACK0100'))
        self.assertEqual(stock.lookups, 0)


if __name__ == "__main__":
    unittest.main()
