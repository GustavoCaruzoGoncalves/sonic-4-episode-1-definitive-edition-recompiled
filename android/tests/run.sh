#!/usr/bin/env bash
# The rules of the touch controls on the PC: android/tests/run.sh [OUT]. Needs javac and the Android SDK (ANDROID_HOME).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; out="${1:-$(mktemp -d)}"; mkdir -p "$out"
jar="$(ls -d "${ANDROID_HOME:-$HOME/Android/Sdk}"/platforms/*/android.jar | tail -1)"
src="$here/../app/src/main/java/com/sonic4recomp"
javac -nowarn -cp "$jar" -d "$out" "$here"/stub/android/util/*.java "$src/TouchVisibility.java" "$src/TouchControlsConfig.java" "$here/TouchVisibilityTest.java"
java -cp "$out:$jar" com.sonic4recomp.TouchVisibilityTest
