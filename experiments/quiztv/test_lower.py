"""Regression cases for the Quiz TV SPU register and AVX2 adapter."""
import unittest

from lower import eligible, vectorize


class LowerTest(unittest.TestCase):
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


if __name__ == "__main__":
    unittest.main()
