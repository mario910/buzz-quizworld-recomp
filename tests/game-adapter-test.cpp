#ifdef NDEBUG
#undef NDEBUG
#endif
#include "framework/game_adapter.h"
#include <cassert>

static void (*dispatch)(ppu_context*);
static int calls;
void buzz_register_video_queue() { calls = 1; }
extern "C" void ps3_hle_register_ctx(uint32_t nid, const char*, void (*fn)(ppu_context*)) {
    assert(calls == 1 && nid == 0x8A85674Du);
    dispatch = fn;
}
bool buzz_edge_inflate(ppu_context* ctx) { calls = calls * 10 + 2; return ctx->lr == 1; }
bool buzz_video_queue_push(ppu_context* ctx) { calls = calls * 10 + 3; return ctx->lr == 2; }
static void missing(ppu_context*) { calls = calls * 10 + 4; }

int main() {
    buzz::adapter::register_media<missing>("test");
    ppu_context ctx{};
    ctx.lr = 1;
    dispatch(&ctx);
    assert(calls == 12);
    calls = 0;
    ctx.lr = 2;
    dispatch(&ctx);
    assert(calls == 23);
    calls = 0;
    ctx.lr = 3;
    dispatch(&ctx);
    assert(calls == 234);
}
