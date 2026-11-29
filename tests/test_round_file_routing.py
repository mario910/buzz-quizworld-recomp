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
        lua = LuaRuntime(unpack_returned_tuples=True)
        lua.globals().hook = chunk
        lua.execute("""
          function state(pack, kind)
            local env = setmetatable({lookups = 0}, {__index = _G})
            env.GetCurrentRoundPackageInfo = function() return 'subject', pack end
            env.GetNextRoundPackageInfo = env.GetCurrentRoundPackageInfo
            env.GetCurrentRoundName = function() return kind end
            env.GetNextRoundName = env.GetCurrentRoundName
            env.IncludeScript = function(name)
              assert(name == 'Generated/BuzzRoutes0150')
              env.lookups = env.lookups + 1
              env.BuzzPackRoundFiles = {['pack0150/subject'] = {AllThatApply='multi',PointStealer='pics'}}
            end
            local run = setfenv(assert(loadstring(hook)), env)
            run()
            local installed = env.GetCurrentRoundPackageInfo
            run()
            assert(installed == env.GetCurrentRoundPackageInfo)
            return env
          end
          local function check(fn, file, pack)
            local a,b = fn(1); assert(a == file and b == pack)
          end
          local first = state('PACK0150','AllThatApply')
          check(first.GetNextRoundPackageInfo,'multi','PACK0150')
          check(first.GetNextRoundPackageInfo,'multi','PACK0150')
          assert(first.lookups == 1)
          -- The new script has neither the first globals nor the old round name.
          local second = state('PACK0150','PointStealer')
          check(second.GetCurrentRoundPackageInfo,'multi','PACK0150')
          check(second.GetNextRoundPackageInfo,'pics','PACK0150')
          local third = state('PACK0150','PointBuilder')
          check(third.GetCurrentRoundPackageInfo,'pics','PACK0150')
          check(third.GetNextRoundPackageInfo,'subject','PACK0150')
          check(third.GetCurrentRoundPackageInfo,'subject','PACK0150')
          assert(third.lookups == 0)
          local stock = state('PACK0100','PointBuilder')
          check(stock.GetNextRoundPackageInfo,'subject','PACK0100')
          assert(stock.lookups == 0)
        """)


if __name__ == "__main__":
    unittest.main()
