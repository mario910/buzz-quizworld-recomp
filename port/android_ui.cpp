#include "android_ui.h"
#include <SDL.h>
#include <SDL_system.h>
#include <android/log.h>
#include <jni.h>
#include <cstdarg>
#include <sstream>

// Static methods of org.buzzrecomp.game.BuzzActivity, called on the SDL
// thread. SDL attaches the thread and owns the activity reference.
namespace buzz_android_ui {
namespace {
struct Call {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    jclass type = nullptr;
    Call() {
        if (!env) return;
        jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
        if (!activity) return;
        type = env->GetObjectClass(activity);
        env->DeleteLocalRef(activity);
    }
    ~Call() { if (env && type) env->DeleteLocalRef(type); }
    jmethodID method(const char* name, const char* signature) {
        if (!type) return nullptr;
        jmethodID id = env->GetStaticMethodID(type, name, signature);
        if (!id) failed(name);
        return id;
    }
    bool failed(const char* name) {
        if (!env->ExceptionCheck()) return false;
        env->ExceptionClear();
        __android_log_print(ANDROID_LOG_ERROR, "Buzz", "BuzzActivity.%s failed", name);
        return true;
    }
    std::string text(jstring value) {
        if (!value) return {};
        const char* chars = env->GetStringUTFChars(value, nullptr);
        std::string result = chars ? chars : "";
        if (chars) env->ReleaseStringUTFChars(value, chars);
        env->DeleteLocalRef(value);
        return result;
    }
    void call_void(const char* name, const char* signature, ...) {
        jmethodID id = method(name, signature);
        if (!id) return;
        va_list args; va_start(args, signature);
        env->CallStaticVoidMethodV(type, id, args);
        va_end(args);
        failed(name);
    }
};
}
float density() {
    float dpi = 0;
    if (SDL_GetDisplayDPI(0, &dpi, nullptr, nullptr) != 0 || dpi < 60) return 1;
    return dpi / 160.0f;
}
GpuDrivers gpu_drivers() {
    GpuDrivers result;
    Call call;
    jmethodID id = call.method("gpuDrivers", "()Ljava/lang/String;");
    if (!id) return result;
    const std::string text = call.text(static_cast<jstring>(call.env->CallStaticObjectMethod(call.type, id)));
    if (call.failed("gpuDrivers")) return result;
    // "selected\nactive\nid\tlabel\n..."
    std::istringstream lines(text);
    std::string line;
    std::getline(lines, result.selected);
    std::getline(lines, result.active);
    while (std::getline(lines, line)) {
        const auto tab = line.find('\t');
        if (tab != std::string::npos) result.installed.push_back({line.substr(0, tab), line.substr(tab + 1)});
    }
    if (result.installed.empty()) result.installed.push_back({"", "System driver"});
    return result;
}
int revision() {
    Call call;
    jmethodID id = call.method("uiRevision", "()I");
    if (!id) return 0;
    const int value = call.env->CallStaticIntMethod(call.type, id);
    return call.failed("uiRevision") ? 0 : value;
}
void select_gpu_driver(const std::string& id) {
    Call call;
    if (!call.type) return;
    jstring value = call.env->NewStringUTF(id.c_str());
    call.call_void("selectGpuDriver", "(Ljava/lang/String;)V", value);
    call.env->DeleteLocalRef(value);
}
void install_gpu_driver() { Call().call_void("installGpuDriver", "()V"); }
bool remove_gpu_driver(const std::string& driver) {
    Call call;
    jmethodID id = call.method("removeGpuDriver", "(Ljava/lang/String;)Z");
    if (!id) return false;
    jstring value = call.env->NewStringUTF(driver.c_str());
    const bool removed = call.env->CallStaticBooleanMethod(call.type, id, value);
    call.env->DeleteLocalRef(value);
    return !call.failed("removeGpuDriver") && removed;
}
void restart_game() { Call().call_void("restartGame", "()V"); }
int touch_mode() {
    Call call;
    jmethodID id = call.method("touchMode", "()I");
    if (!id) return touch_auto;
    const int value = call.env->CallStaticIntMethod(call.type, id);
    return call.failed("touchMode") ? touch_auto : value;
}
void set_touch_mode(int mode) { Call().call_void("setTouchMode", "(I)V", jint(mode)); }
void menu_visible(bool open) { Call().call_void("menuVisible", "(Z)V", jboolean(open)); }
}
