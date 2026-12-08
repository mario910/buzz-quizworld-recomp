#!/usr/bin/env bash
# Build the on-device compiler for the Android split shell and assemble the
# directory Gradle takes as -PbuzzToolchain=OUT.
#
#   tools/android/build-toolchain.sh NDK_DIR WORK_DIR OUT_DIR
#
# clang and lld 21.1.8 are cross-built from the official LLVM release source
# (AArch64 only, static libc++, Android API 29). The result is a one-off,
# cacheable artifact (~10 minutes on 16 threads); it does not depend on the
# game or on this repository's sources.
#
# OUT_DIR/jniLibs/arm64-v8a/libclang.so, liblld.so
#     The executables, named lib*.so so Android installs them into the app's
#     native library directory, the only app location it lets an app execute.
# OUT_DIR/kit/lib/clang/21/...    clang resource headers + compiler runtime
# OUT_DIR/kit/sysroot/...         NDK headers and API 29 link libraries
set -euo pipefail
NDK=$(realpath "$1"); WORK=$(realpath -m "$2"); OUT=$(realpath -m "$3")
LLVM_VERSION=21.1.8
LLVM_TARBALL=llvm-project-$LLVM_VERSION.src.tar.xz
LLVM_SHA256=4633a23617fa31a3ea51242586ea7fb1da7140e426bd62fc164261fe036aa142
HOST=$NDK/toolchains/llvm/prebuilt/linux-x86_64
mkdir -p "$WORK"; cd "$WORK"
if [ ! -f $LLVM_TARBALL ]; then
    curl -sfL -o $LLVM_TARBALL \
        https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM_VERSION/$LLVM_TARBALL
fi
echo "$LLVM_SHA256  $LLVM_TARBALL" | sha256sum -c -
if [ ! -d src ]; then
    mkdir src
    tar xf $LLVM_TARBALL -C src --strip-components=1 \
        llvm-project-$LLVM_VERSION.src/{llvm,clang,lld,cmake,third-party,libunwind/include}
fi
if [ ! -x build/bin/clang-21 ] || [ ! -x build/bin/lld ]; then
    cmake -G Ninja -S src/llvm -B build \
        -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static \
        -DCMAKE_BUILD_TYPE=Release -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=AArch64 \
        -DLLVM_HOST_TRIPLE=aarch64-unknown-linux-android29 \
        -DLLVM_DEFAULT_TARGET_TRIPLE=aarch64-unknown-linux-android29 \
        -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF \
        -DLLVM_ENABLE_TERMINFO=OFF -DLLVM_ENABLE_LIBEDIT=OFF \
        -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF \
        -DLLVM_INCLUDE_DOCS=OFF -DCLANG_ENABLE_ARCMT=OFF -DCLANG_ENABLE_STATIC_ANALYZER=OFF \
        -DCLANG_PLUGIN_SUPPORT=OFF \
        -DCROSS_TOOLCHAIN_FLAGS_NATIVE="-DCMAKE_C_COMPILER=clang;-DCMAKE_CXX_COMPILER=clang++"
    cmake --build build --parallel "${BUZZ_ANDROID_BUILD_JOBS:-4}" --target clang lld
fi

rm -rf "$OUT"; mkdir -p "$OUT/jniLibs/arm64-v8a" "$OUT/kit"
"$HOST/bin/llvm-strip" -o "$OUT/jniLibs/arm64-v8a/libclang.so" build/bin/clang-21
"$HOST/bin/llvm-strip" -o "$OUT/jniLibs/arm64-v8a/liblld.so" build/bin/lld

# Resource headers from this clang; the compiler runtime the NDK links into
# every shared library (builtins, unwinder) under this clang's triple path.
RES=$OUT/kit/lib/clang/21
mkdir -p "$RES/lib/aarch64-none-linux-android29"
cp -r build/lib/clang/21/include "$RES/include"
cp "$HOST/lib/clang/21/lib/linux/libclang_rt.builtins-aarch64-android.a" \
    "$RES/lib/aarch64-none-linux-android29/libclang_rt.builtins.a"
cp "$HOST/lib/clang/21/lib/linux/aarch64/libunwind.a" "$RES/lib/aarch64-none-linux-android29/libunwind.a"

# NDK sysroot: shared and AArch64 headers, API 29 stubs, static libc++.
SYS=$HOST/sysroot
mkdir -p "$OUT/kit/sysroot/usr/lib/aarch64-linux-android"
rsync -a --exclude '/arm-linux-androideabi' --exclude '/i686-linux-android' \
    --exclude '/x86_64-linux-android' --exclude '/riscv64-linux-android' \
    "$SYS/usr/include/" "$OUT/kit/sysroot/usr/include/"
cp -r "$SYS/usr/lib/aarch64-linux-android/29" "$OUT/kit/sysroot/usr/lib/aarch64-linux-android/29"
for lib in libc++_static.a libc++abi.a; do
    cp "$SYS/usr/lib/aarch64-linux-android/$lib" "$OUT/kit/sysroot/usr/lib/aarch64-linux-android/"
done

for project in llvm clang lld; do
    install -Dm644 "src/$project/LICENSE.TXT" "$OUT/kit/licenses/llvm/$project.txt"
done
install -Dm644 "$NDK/NOTICE" "$OUT/kit/licenses/android-ndk/NOTICE"
install -Dm644 "$NDK/NOTICE.toolchain" "$OUT/kit/licenses/android-ndk/NOTICE.toolchain"
du -sh "$OUT/jniLibs" "$OUT/kit"
