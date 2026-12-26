#!/usr/bin/env bash
# Build the unsigned, source-only Android shell for a release version.
# Usage: build-release.sh VERSION SDL_SOURCE TOOLCHAIN BUZZ_PREPARE OUTPUT
set -euo pipefail

if [[ $# != 5 ]]; then
    echo "Usage: $0 VERSION SDL_SOURCE TOOLCHAIN BUZZ_PREPARE OUTPUT" >&2
    exit 2
fi

repo=$(cd "$(dirname "$0")/../.." && pwd)
version=$1
sdl=$(realpath "$2")
toolchain=$(realpath "$3")
prepare=$(realpath "$4")
output=$(realpath -m "$5")

# Exercise the upgrade path on the host JVM before packaging the Android shell.
android_jar="$ANDROID_HOME/platforms/android-35/android.jar"
classes="$repo/android/build/disc-frontend-test"
javac -cp "$android_jar" -d "$classes" \
    "$repo/android/app/src/main/java/org/buzzrecomp/game/ModuleBuilder.java" \
    "$repo/tests/DiscFrontendTest.java"
java -cp "$classes:$android_jar" org.buzzrecomp.game.DiscFrontendTest

mapfile -t profile < <(grep -E '^buzz[A-Za-z0-9]+=' "$repo/android/profiles/mobile-cpu.properties" |
    grep -v '^buzzGameModule=' | sed 's/^/-P/;s/\r$//')

gradle --no-daemon -Dorg.gradle.jvmargs=-Xmx2g -p "$repo/android" \
    "${profile[@]}" \
    "-PsdlSource=$sdl" "-PbuzzToolchain=$toolchain" "-PbuzzPrepare=$prepare" \
    -PbuzzGameModule=true "-PbuzzReleaseVersion=$version" \
    :app:assembleRelease

mkdir -p "$(dirname "$output")"
cp "$repo/android/app/build/outputs/apk/release/app-release-unsigned.apk" "$output"
