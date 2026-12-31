#include "framework/media/video_queue.h"

bool buzz_video_queue_push(ppu_context* ctx) {
    return buzz::media::push<0x4906d4, 0x490a30>(ctx);
}

void buzz_register_video_queue() {
    buzz::media::register_video_queue<0x490d84>();
}
