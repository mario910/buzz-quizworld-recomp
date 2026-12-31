#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <atomic>
#include <future>
#include "../port/vulkan_shader_writer.h"

static std::promise<void> release;
static std::promise<void> entered;
static std::atomic<unsigned> saved{0};
static const auto caller = std::this_thread::get_id();

static void save(const std::string& path, const std::string& key, const std::vector<unsigned>& words)
{
    if (path == "sync") {
        assert(std::this_thread::get_id() == caller);
    } else {
        assert(std::this_thread::get_id() != caller);
        if (path == "first") {
            entered.set_value();
            release.get_future().wait();
        }
        assert(key == "original" && words == std::vector<unsigned>({1, 2, 3}));
    }
    ++saved;
}

int main()
{
    {
        BuzzShaderWriter writer(save, false);
        writer.write("sync", "disabled", {4});
        assert(saved == 1);
    }
    {
        BuzzShaderWriter writer(save, true);
        std::string key = "original";
        std::vector<unsigned> words{1, 2, 3};
        writer.write("first", key, words);
        entered.get_future().wait();
        key.clear();
        words.clear();
        // Queue pressure and oversized entries fall back without waiting
        // for the blocked worker. Its copies outlive the caller's buffers.
        for (int i = 0; i < 256; ++i) writer.write("queued", "original", {1, 2, 3});
        writer.write("sync", "full", {});
        assert(saved == 2);
        release.set_value();
        writer.flush();
        assert(saved == 259);
        writer.write("sync", "large", std::vector<unsigned>(1024 * 1024));
        assert(saved == 260);
        writer.write("last", "original", {1, 2, 3});
    }
    assert(saved == 261);
}
