#!/usr/bin/env bash
# Streams SWO (ITM port 0) from a J-Link, surviving board power-off and resets.
# Run once and leave it running:   tools/swo_view.sh [swo_hz]
# The firmware must call DEBUG_IO_Init(SystemCoreClock, <swo_hz>) in a Debug build.
# Also writes everything to swo_<date>.log in the current directory.
set -u

DEVICE=STM32F103RC
CPU_HZ=72000000
SWO_HZ=${1:-2000000}
LOG="swo_$(date +%Y%m%d_%H%M%S).log"

# True when the J-Link can see and connect to a powered target.
target_up() {
    local cmd
    cmd=$(mktemp)
    printf 'exit\n' >"$cmd"
    JLinkExe -device "$DEVICE" -if SWD -speed 4000 -autoconnect 1 -NoGui 1 -CommandFile "$cmd" \
        2>/dev/null | grep -q "Cortex-M3 identified"
    local ok=$?
    rm -f "$cmd"
    return $ok
}

echo "Logging to $LOG (Ctrl-C to quit)"
trap 'echo; exit 0' INT

while true; do
    if ! target_up; then
        printf '\r[swo_view] waiting for target...'
        sleep 1
        continue
    fi
    echo
    echo "[swo_view] target up, streaming"
    # The viewer hangs on "Could not connect", so watch its output and restart it when that happens.
    JLinkSWOViewerCLExe -device "$DEVICE" -cpufreq "$CPU_HZ" -swofreq "$SWO_HZ" -itmmask 0x1 \
        </dev/null 2>&1 |
        while IFS= read -r line; do
            case "$line" in
            *"Could not connect"*)
                pkill -f JLinkSWOViewerCLExe
                break
                ;;
            *SEGGER* | *"****"* | "*"*"*" | *Usage:* | *"stimulus port"* | *"------"* | "  "*) ;;
            *) printf '%s\n' "$line" | tee -a "$LOG" ;;
            esac
        done
    echo "[swo_view] viewer stopped, reconnecting"
    sleep 1
done
