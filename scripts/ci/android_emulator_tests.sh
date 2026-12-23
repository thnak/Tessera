#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Runs the Android unit/null-GPU test executables on the emulator started by the CI action.
# The action executes its `script` input line by line, so keep the logic in a real shell script.
#
# The emulator runner can start this script before the adb server/device is reachable; every adb
# call then fails with "Unable to connect to adb daemon on port: 5037". The readiness handshake
# below (server restart, wait-for-device, boot-completed) is bounded and reports diagnostics.

set -euo pipefail

log() { printf '[android-emulator] %s\n' "$*"; }

# Resolve the SDK/platform-tools even when the action did not export them into this shell.
sdk_root="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-/usr/local/lib/android/sdk}}"
if [[ -d "$sdk_root/platform-tools" ]]; then
    export ANDROID_SDK_ROOT="$sdk_root"
    export ANDROID_HOME="$sdk_root"
    export PATH="$sdk_root/platform-tools:$PATH"
fi

ADB_START_ATTEMPTS="${ADB_START_ATTEMPTS:-10}"
ADB_BOOT_TIMEOUT="${ADB_BOOT_TIMEOUT:-600}"
ADB_STEP_TIMEOUT="${ADB_STEP_TIMEOUT:-60}"
ADB_PUSH_TIMEOUT="${ADB_PUSH_TIMEOUT:-180}"
TEST_TIMEOUT="${TEST_TIMEOUT:-2400}"

if ! command -v adb >/dev/null 2>&1; then
    log "ERROR: adb is not on PATH (ANDROID_SDK_ROOT=${ANDROID_SDK_ROOT:-unset})"
    exit 1
fi

adb_run() { timeout "$ADB_STEP_TIMEOUT" adb "$@"; }

dump_diagnostics() {
    log "adb: $(command -v adb)"
    log "ANDROID_SDK_ROOT=${ANDROID_SDK_ROOT:-unset} ANDROID_HOME=${ANDROID_HOME:-unset}"
    timeout 15 adb devices -l || true
    timeout 15 adb shell getprop sys.boot_completed || true
    timeout 15 adb shell getprop dev.bootcomplete || true
    timeout 15 adb shell service check package || true
}

die() {
    log "ERROR: $*"
    dump_diagnostics
    exit 1
}

start_adb_server() {
    log "restarting the adb server"
    timeout 15 adb kill-server >/dev/null 2>&1 || true
    local attempt=1
    local output=""
    while (( attempt <= ADB_START_ATTEMPTS )); do
        if output="$(timeout 20 adb start-server 2>&1)"; then
            log "adb server started (attempt ${attempt})"
            return 0
        fi
        log "adb start-server attempt ${attempt} failed: ${output//$'\n'/ }"
        sleep 2
        attempt=$((attempt + 1))
    done
    die "adb server did not start after ${ADB_START_ATTEMPTS} attempts"
}

wait_for_device() {
    local attempt=1
    while (( attempt <= 30 )); do
        if timeout 20 adb wait-for-device shell true >/dev/null 2>&1; then
            log "emulator device is connected (attempt ${attempt})"
            return 0
        fi
        sleep 2
        attempt=$((attempt + 1))
    done
    die "no emulator device became available within the wait-for-device retries"
}

wait_for_boot() {
    local deadline=$((SECONDS + ADB_BOOT_TIMEOUT))
    local booted=""
    local devboot=""
    local package=""
    while (( SECONDS < deadline )); do
        booted="$(timeout 15 adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r\n ' || true)"
        devboot="$(timeout 15 adb shell getprop dev.bootcomplete 2>/dev/null | tr -d '\r\n ' || true)"
        package="$(timeout 15 adb shell service check package 2>/dev/null | tr -d '\r' || true)"
        if [[ "$booted" == "1" && ( "$devboot" == "1" || "$package" == *found* ) ]]; then
            log "emulator boot completed (sys.boot_completed=${booted} dev.bootcomplete=${devboot:-unset})"
            return 0
        fi
        sleep 5
    done
    die "emulator did not finish booting within ${ADB_BOOT_TIMEOUT}s (sys.boot_completed=${booted:-?}, dev.bootcomplete=${devboot:-?}, package=${package:-?})"
}

start_adb_server
wait_for_device
wait_for_boot
adb_run shell getprop ro.build.version.sdk || true

test_dir=/data/local/tmp/tessera
adb_run shell rm -rf "$test_dir"
adb_run shell mkdir -p "$test_dir"

# The tests were built from this copy of the sources; the device needs it at the same path.
src_dir=/data/local/tmp/tessera-src
[[ -d "$src_dir" ]] || die "source copy not found: $src_dir"
adb_run shell rm -rf "$src_dir"
timeout "$ADB_PUSH_TIMEOUT" adb push "$src_dir" /data/local/tmp/ >/dev/null

# Host-only tests: font fixtures, repo-file/golden readers (IR, lowering, schema, rules layering,
# the CPU golden image readers, theme/status docs, argument-taking font and archive tests) and GPU
# fixture comparisons stay with the host platforms.
#
# corpus_measure_tests is host-only for the same reason: the build bakes the absolute
# TESSERA_CORPUS_DIR/TESSERA_CORPUS_GOLDEN paths into the binary, so on the device it fails with
# "the corpus directory is readable" instead of measuring anything. It is a golden reader, so the
# host lanes cover it.
#
# One binary is on the device at a time: all of them together do not fit on the emulator's data
# partition. Debug info is stripped from the pushed copy for the same reason.
strip_tool="$(ls "$sdk_root"/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip 2>/dev/null | sort -V | tail -n1 || true)"
stripped="$(mktemp)"
trap 'rm -f "$stripped"' EXIT

deadline=$((SECONDS + TEST_TIMEOUT))
ran=0
failed=()
for binary in build/android-tests/tests/unit/*_tests build/android-tests/tests/gpu/*_tests; do
    [[ -f "$binary" ]] || die "test binary not found: $binary"
    t="${binary##*/}"
    case "$t" in font_face_tests|freetype_metrics_tests|glyph_raster_tests|glyph_atlas_tests|harfbuzz_shaper_tests|fallback_shaper_tests|glyph_atlas_faces_tests|glyph_color_tests|emoji_font_tests|tofu_placeholder_tests|text_render_faces_tests|text_render_tests|ir_json_tests|ir_layering_tests|rules_layering_tests|lowering_golden_tests|lowering_layering_tests|library_tsx_parity_tests|schema_golden_tests|schema_layering_tests|cpu_wide_golden_tests|path_texture_draw_tests|generated_ui_memory_tests|ir_ids_stability_tests|instrument_theme_tests|library_button_lowering_tests|library_button_style_tests|library_safe_area_lowering_tests|lowering_callback_forward_tests|property_status_tests|text_measure_paint_tests|tracing_strip_tests|corpus_measure_tests|font_features_tests|font_features_caps_tests|weighted_shaper_tests) continue;; esac
    (( SECONDS < deadline )) || die "test run exceeded ${TEST_TIMEOUT}s after ${ran} executables"

    if [[ -n "$strip_tool" ]]; then
        "$strip_tool" --strip-unneeded -o "$stripped" "$binary"
    else
        cp "$binary" "$stripped"
    fi
    timeout "$ADB_PUSH_TIMEOUT" adb push "$stripped" "$test_dir/$t" >/dev/null || die "push failed: $t"
    echo "== $t"
    code=0
    adb_run shell "cd $test_dir && chmod +x $t && ./$t" </dev/null || code=$?
    if (( code != 0 )); then
        echo "FAILED $t exit=$code"
        failed+=("$t")
    fi
    adb_run shell rm -f "$test_dir/$t" </dev/null
    ran=$((ran + 1))
done
[[ "$ran" -gt 0 ]] || die "no test executables found under build/android-tests/tests"

if (( ${#failed[@]} > 0 )); then
    log "${#failed[@]} of ${ran} test executables failed: ${failed[*]}"
    dump_diagnostics
    exit 1
fi

log "all ${ran} Android test executables passed on the emulator"
