#include <stdio.h>
#include <stdlib.h>

// Read once before the SDK starts any worker. The same values select the
// helpers in the generated code and the FP environment in the scheduler.
int tv_locals, tv_jobs_enabled, tv_geometry_driver;
int tv_skin_simd, tv_edge_regions;
int tv_fp_32, tv_fp_33, tv_fp_34, tv_fp_35, tv_fp_36, tv_fp_37, tv_fp_39, tv_fp_40;
int tv_fp_41, tv_fp_42, tv_fp_44;

int quiztv_native_rtz(int image) {
    switch (image) {
        case 32: return tv_fp_32;
        case 33: return tv_fp_33;
        case 34: return tv_fp_34;
        case 35: return tv_fp_35;
        case 36: return tv_fp_36;
        case 37: return tv_fp_37;
        case 39: return tv_fp_39;
        case 40: return tv_fp_40;
        case 41: return tv_fp_41;
        case 42: return tv_fp_42;
        case 44: return tv_fp_44;
        default: return 0;
    }
}

static int mode(const char* key) {
    const char* value = getenv(key);
    if (!value) return 1;
    return value[0] >= '0' && value[0] <= '2' && !value[1] ? value[0]-'0' : 0;
}

__attribute__((constructor)) static void register_native(void) {
    tv_locals = mode("QUIZTV_LOCALS");
    tv_jobs_enabled = mode("QUIZTV_JOBS");
    tv_edge_regions = getenv("QUIZTV_EDGE_REGIONS") ? mode("QUIZTV_EDGE_REGIONS") : 0;
    if (getenv("QUIZTV_FRAME_PROFILE"))
        fprintf(stderr, "[quiztv-fp] edge_regions=%d\n", tv_edge_regions);
    tv_skin_simd = getenv("QUIZTV_SKIN_SIMD") && mode("QUIZTV_SKIN_SIMD") == 1;
#ifdef BUZZ_MUSIC_FP
    tv_fp_35 = tv_fp_44 = mode("QUIZTV_AUX");
    tv_fp_37 = tv_fp_42 = mode("QUIZTV_GEOMETRY");
    const int geometry = tv_fp_37;
    tv_fp_32 = tv_fp_34 = tv_fp_41 = mode("QUIZTV_ANIMATION");
    tv_geometry_driver = tv_jobs_enabled && tv_fp_37 == 1 && tv_fp_32 == 1 && mode("QUIZTV_DRIVER");
#else
    tv_fp_35 = tv_fp_36 = tv_fp_37 = mode("QUIZTV_AUX");
    fprintf(stderr, "[quiztv-fp] jobs 35-37=%d\n", tv_fp_35);
    tv_fp_34 = tv_fp_39 = mode("QUIZTV_GEOMETRY");
    const int geometry = tv_fp_34;
    tv_geometry_driver = tv_jobs_enabled && tv_fp_34 == 1 && mode("QUIZTV_DRIVER");
    tv_fp_32 = tv_fp_33 = tv_fp_40 = mode("QUIZTV_ANIMATION");
#endif
    fprintf(stderr, "[quiztv-fp] geometry=%d animation=%d driver=%d skin_simd=%d\n",
            geometry, tv_fp_32, tv_geometry_driver, tv_skin_simd);
}
