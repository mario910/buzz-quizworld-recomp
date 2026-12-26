#!/usr/bin/env bash
set -euo pipefail

repo=$(cd -- "$(dirname "$0")/.." && pwd)
# Exercise the upgrade path on the host JVM before packaging the Android shell.
android_jar="$ANDROID_HOME/platforms/android-35/android.jar"
classes="$repo/android/build/disc-frontend-test"
javac -cp "$android_jar" -d "$classes" \
    "$repo/android/app/src/main/java/org/buzzrecomp/game/ModuleBuilder.java" \
    "$repo/tests/DiscFrontendTest.java"
java -cp "$classes:$android_jar" org.buzzrecomp.game.DiscFrontendTest "$repo/port/frontend_policy.cpp"
