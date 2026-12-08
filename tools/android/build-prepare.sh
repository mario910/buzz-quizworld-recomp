#!/usr/bin/env bash
# Build BuzzPrepare for the Android split shell and assemble the directory
# Gradle takes as -PbuzzPrepare=OUT.
#
#   tools/android/build-prepare.sh NDK_DIR QT_ANDROID QT_HOST WORK_DIR OUT_DIR
#
# QT_ANDROID: Qt 6.8 for Android arm64-v8a (qtbase is enough), QT_HOST: the
# same Qt version for Linux x86_64 (moc/rcc), e.g. from download.qt.io
# online/qtsdkrepository: qt.qt6.683.android_arm64_v8a qtbase and
# qt.qt6.683.linux_gcc_64 qtbase + icu.
#
# Qt for Android needs the app's Java VM, so BuzzPrepare is a library
# (libbuzzprepare.so) that PrepareService runs in its own process. AES is built
# in (ARMv8 AES instructions); HTTPS downloads go through Java.
#
# OUT_DIR/jniLibs/arm64-v8a/  libbuzzprepare.so, libQt6Core/Network, libc++_shared.so
# OUT_DIR/jar/Qt6Android.jar  Qt's Java classes (QtNative), loaded by Qt Core
set -euo pipefail
NDK=$(realpath "$1"); QT=$(realpath "$2"); QT_HOST=$(realpath "$3")
WORK=$(realpath -m "$4"); OUT=$(realpath -m "$5")
REPO=$(cd "$(dirname "$0")/../.." && pwd)
cmake -G Ninja -S "$REPO/preparation" -B "$WORK" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    -DBUZZ_PREPARE_CLI_ONLY=ON -DCMAKE_TOOLCHAIN_FILE="$QT/lib/cmake/Qt6/qt.toolchain.cmake" \
    -DQT_HOST_PATH="$QT_HOST" -DQT_CHAINLOAD_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_NDK="$NDK" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared
cmake --build "$WORK" --parallel "${BUZZ_ANDROID_BUILD_JOBS:-4}" --target BuzzPrepare

rm -rf "$OUT"; mkdir -p "$OUT/jniLibs/arm64-v8a" "$OUT/jar"
cp "$WORK/libbuzzprepare.so" "$QT/lib/libQt6Core_arm64-v8a.so" "$QT/lib/libQt6Network_arm64-v8a.so" \
    "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" \
    "$OUT/jniLibs/arm64-v8a/"
cp "$QT/jar/Qt6Android.jar" "$OUT/jar/"
du -sh "$OUT"
