#include "framework/media/video_queue.h"

bool buzz_video_queue_push(ppu_context* ctx) {
    return buzz::media::push<0x441d9c, 0x442104>(ctx);
}

void buzz_register_video_queue() {
    buzz::media::register_video_queue<0x442458>();
}
