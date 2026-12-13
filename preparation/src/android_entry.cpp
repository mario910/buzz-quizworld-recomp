// JNI entry of libbuzzprepare.so: PrepareService runs one BuzzPrepare command
// line in its own process, with stdout/stderr going to a log file.
#include <jni.h>
#include <cstdio>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "android_fetch.h"

extern "C" int buzz_prepare_main(int argc, char **argv);

namespace {
// BuzzPrepare runs on the thread that called runNative; downloads use its JNIEnv.
JNIEnv *runEnv = nullptr;
jclass runClass = nullptr;
} // namespace

namespace prepare {
QByteArray androidFetch(const char *url, qsizetype limit) {
    if (!runEnv)
        return {};
    const jmethodID fetch = runEnv->GetStaticMethodID(runClass, "fetch", "(Ljava/lang/String;I)[B");
    jstring text = runEnv->NewStringUTF(url);
    auto bytes = static_cast<jbyteArray>(runEnv->CallStaticObjectMethod(runClass, fetch, text, jint(limit)));
    runEnv->DeleteLocalRef(text);
    if (runEnv->ExceptionCheck()) {
        runEnv->ExceptionClear();
        return {};
    }
    QByteArray result;
    if (bytes) {
        result.resize(runEnv->GetArrayLength(bytes));
        runEnv->GetByteArrayRegion(bytes, 0, jsize(result.size()), reinterpret_cast<jbyte *>(result.data()));
        runEnv->DeleteLocalRef(bytes);
    }
    return result;
}
} // namespace prepare

extern "C" JNIEXPORT jint JNICALL Java_org_buzzrecomp_game_PrepareService_runNative(JNIEnv *env, jclass type,
                                                                                    jobjectArray arguments,
                                                                                    jstring logPath) {
    runEnv = env;
    runClass = type;
    const char *log = env->GetStringUTFChars(logPath, nullptr);
    const int fd = open(log, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    env->ReleaseStringUTFChars(logPath, log);
    if (fd < 0)
        return 125;
    std::fflush(stdout);
    std::fflush(stderr);
    dup2(fd, STDOUT_FILENO);
    dup2(fd, STDERR_FILENO);
    close(fd);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);

    std::vector<std::string> storage{"BuzzPrepare"};
    const jsize count = env->GetArrayLength(arguments);
    for (jsize i = 0; i < count; ++i) {
        auto value = static_cast<jstring>(env->GetObjectArrayElement(arguments, i));
        const char *text = env->GetStringUTFChars(value, nullptr);
        storage.emplace_back(text);
        env->ReleaseStringUTFChars(value, text);
        env->DeleteLocalRef(value);
    }
    std::vector<char *> argv;
    for (auto &argument : storage)
        argv.push_back(argument.data());
    argv.push_back(nullptr);
    int argc = int(storage.size());
    const int status = buzz_prepare_main(argc, argv.data());
    std::fflush(stdout);
    std::fflush(stderr);
    return status;
}
