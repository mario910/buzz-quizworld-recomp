"""Regression cases for the Quiz TV SPU register and AVX2 adapter."""
import unittest

from lower import eligible, vectorize
from flow import fuse
from timing import budget, pacing, park_counts, clock, job_phases, metrics, times, waits
from stages import compile_stage, skin_pairs


class LowerTest(unittest.TestCase):
    def test_skin_pairs(self):
        first = "    r4 = tv_shuffle(r1, r1, r2);"
        second = "    r5 = spu_shufb(r3, r3, r2);"
        self.assertIn("tv_skin_pair(r1, r3, r2, &r4, &r5);", skin_pairs(first+"\n"+second))
        for barrier in ("loc_00001000:", "    goto loc_00001000;", "    r2 = spu_il(3);",
                        "    r3 = spu_il(3);", "    r6 = spu_ori(r5, 0);",
                        "    tv_split(v8_pair(r8, r7), &r3, &r6);",
                        "    spu_ls_write128(ctx, r1._u32[0], r5);"):
            code = "\n".join((first, barrier, second))
            self.assertEqual(skin_pairs(code), code)
        for other in ("    r5 = spu_shufb(r4, r4, r2);", "    r5 = spu_shufb(r3, r3, r8);",
                      "    r5 = spu_shufb(r1, r3, r2);", "    r5 = spu_cuflt(r3, 155);"):
            code = first+"\n"+other
            self.assertEqual(skin_pairs(code), code)
        weights = "    r4 = spu_cuflt(r1, 155);\n    r5 = spu_cuflt(r3, 155);"
        self.assertIn("tv_skin_weights(r1, r3, &r4, &r5);", skin_pairs(weights))
        self.assertNotIn("tv_skin_weights", skin_pairs(weights.replace("155", "154")))

    def test_frame_clock(self):
        log = ("[tv-clock] dt=1000 frames=1 idle=9 fifo=7 display=3 waits=2 drains=3\n"
               "[tv-clock] dt=1000 frames=2 idle=6 fifo=4 display=1 waits=3 drains=5\n")
        self.assertEqual(clock(log, 1, 2), [3, 2, .5, 1.5, 2.5])
        self.assertIsNone(clock(log, .5, 1.5))
        self.assertEqual(clock(log, 0, 2)[0], 5)

    def test_phase_totals_are_weighted_by_job_count(self):
        log = """[tv-clock] dt=1000 frames=45
[jobphase] image=35 n=100 setup=0.001s run=0.002s post=0.000s average=30.2us
[jobphase] image=35 n=300 setup=0.002s run=0.004s post=0.000s average=20.2us
[tv-clock] dt=1000 frames=45
[jobphase] image=36 n=100 setup=0.001s run=0.001s post=0.000s average=20.0us
"""
        self.assertEqual(job_phases(log, 1, 2), {35: (400, 7.5, 15, 0, 22.7)})
        self.assertEqual(job_phases(log, 3, 5), {})

    def test_pair(self):
        code = "r1 = spu_fma(r2, r3, r4);\nr5 = spu_fma(r6, r3, r8);"
        self.assertEqual(vectorize(code).strip(),
                         "tv_split(v8_fma(v8_pair(r2, r6), v8_pair(r3, r3), "
                         "v8_pair(r4, r8)), &r1, &r5);")

    def test_dependencies(self):
        for middle in ["r3 = spu_il(0);", "r7 = spu_ori(r5, 0);",
                       "r5 = spu_il(0);", "loc_00000008:",
                       "if (r1._u32[0] != 0) goto loc_00000008;"]:
            code = f"r1 = spu_fm(r2, r6);\n{middle}\nr5 = spu_fm(r3, r4);"
            self.assertEqual(vectorize(code), code)
        for last in ["r5 = spu_fm(r1, r4);", "r2 = spu_fm(r3, r4);",
                     "r1 = spu_fm(r3, r4);"]:
            code = f"r1 = spu_fm(r2, r6);\n{last}"
            self.assertEqual(vectorize(code), code)

    def test_context_barriers(self):
        self.assertTrue(eligible("ctx->gpr[0] = spu_ls_read128(ctx, 32);"))
        self.assertFalse(eligible("ctx->gpr[0] = spu_rdch(ctx, 2);"))
        self.assertFalse(eligible("spu_wrch(ctx, 2, ctx->gpr[4]);"))
        self.assertFalse(eligible("ctx->gpr[0] = spu_il(ctx->pc);"))


class JobTests(unittest.TestCase):
    def test_branch_fusion(self):
        src = """void tv_job_32_spu_func_00000010(spu_context* ctx) {
    ctx->pc = 0x18; g_spu_trampoline_fn = tv_job_32_spu_func_00000018; return;
}
void tv_job_32_spu_func_00000018(spu_context* ctx) {
    tv_job_32_spu_func_00000020(ctx);
    SPU_RET(ctx);
}
void tv_job_32_spu_func_00000020(spu_context* ctx) {
    g_spu_trampoline_fn = spu_indirect_branch; return;
}"""
        with self.assertRaisesRegex(ValueError, "stage boundaries"):
            fuse(src, 32, src, vectorize)
        code = fuse(src, 32)
        self.assertEqual(code.count("static __attribute__((noinline)) void flow_"), 2)
        self.assertIn("++ctx->steps; goto entry_00000018;", code)
        self.assertIn("g_spu_trampoline_fn = tv_job_32_spu_func_00000018; return;", code)
        self.assertIn("g_spu_trampoline_fn = spu_indirect_branch; return;", code)
        with self.assertRaises(ValueError):
            fuse(src.replace("}\nvoid", "}\nint global;\nvoid"), 32)

    def test_clip(self):
        code = ("r1 = spu_fcgt(r2, r3);\n"
                "/* branch hint (ignored) */;\n"
                "r4 = spu_fcgt(r5, r3);\nr6 = spu_gbh(r4);")
        self.assertTrue(eligible(code.splitlines()[1]))
        self.assertIn("v8_fcgt(", vectorize(code))
        self.assertIn("tv_clip_bits(r4)", vectorize(code))

    def test_pacing_keeps_empty_seconds(self):
        stamps = [0, .5, 1, 3, 3.25, 3.75, 4]
        self.assertEqual(pacing(stamps, 0, 4), (0, 1.5, 3, 6))
        self.assertIsNone(pacing(stamps, .5, 1.5))

    def test_park_counts(self):
        log = """[tv-clock] dt=1000 frames=10
[tv-park] checked=9 changed=5
[tv-clock] dt=1000 frames=20
[tv-dma] park_signals=1
[tv-park] checked=15 changed=4 armed=10"""
        self.assertEqual(park_counts(log, 1, 2, "[tv-park]", ["armed"]), [0.5])
        self.assertEqual(park_counts(log, 1, 2, "[tv-park]", ["checked", "changed"]), [0.75, 0.2])
        self.assertIsNone(park_counts(log, 0.5, 1.5, "[tv-park]", ["changed"]))

    def test_shuffle(self):
        for source in ["r2", "r3"]:
            code = f"r4 = spu_shufb(r2, {source}, r4);"
            for job in (32, 34):
                self.assertEqual(vectorize(code, job), f"r4 = tv_shuffle(r2, {source}, r4);")
            for job in (None, 33, 39, 40):
                self.assertEqual(vectorize(code, job), code)

    def test_stage_barriers(self):
        pc = "00002540"
        for code in ["ctx->gpr[0] = spu_il(1);", "ctx->ls = 0;", "channel(ctx);"]:
            with self.assertRaises(ValueError):
                compile_stage(32, [pc], {pc: code}, "", str, vectorize)

    def test_waits(self):
        row = ("[RSX vulkan] perf dt_ms=500 fence_subset_ms=50 copy_wait_ms=40 "
               "window_wait_ms=5 acquire_ms=1\n")
        self.assertEqual(waits(row * 3, 0.25, 1.0), [100, 80, 10, 2])
        self.assertIsNone(waits(row, 0, 0.25))

    def test_frame_budget(self):
        stamps = [i/100 for i in range(100)] + [1.02, 1.07]
        excess, p99, within = budget(stamps, 0, 1.02, 100)
        self.assertAlmostEqual(excess, .2)
        self.assertAlmostEqual(p99, 10)
        self.assertEqual(within, 99)
        for target in (0, -1, float("nan"), float("inf")):
            with self.assertRaises(ValueError):
                budget(stamps, 0, 1.02, target)

    def test_frame_timing(self):
        log = """[quiztv-frame] 1000000000
[RSX FPS] display=100
[quiztv-frame] 1040000000
[quiztv-frame] 1100000000
[quiztv-frame] 1300000000"""
        n, fps, mean, p95, worst = metrics(times(log), 0, .15)
        self.assertEqual(n, 2)
        self.assertAlmostEqual(fps, 20)
        self.assertAlmostEqual(mean, 50)
        self.assertAlmostEqual(p95, 60)
        self.assertAlmostEqual(worst, 60)
        with self.assertRaises(ValueError):
            times(log + "\n[quiztv-frame] 123")


if __name__ == "__main__":
    unittest.main()
