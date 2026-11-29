#!/usr/bin/env bash
# Streams SWO (ITM port 0) from a J-Link, reconnecting after board power-off and resets.
# Run once and leave it running:   tools/swo_view.sh [swo_hz]
# The firmware must call DEBUG_IO_Init(SystemCoreClock, <swo_hz>) in a Debug build.
# Only one J-Link program can use SWO at a time: end VS Code debug sessions and close JLinkExe.
# Also writes everything to swo_<date>.log in the current directory.
set -u

DEVICE=STM32F103RC
CPU_HZ=72000000
SWO_HZ=${1:-2000000}
LOG="swo_$(date +%Y%m%d_%H%M%S).log"
SILENCE_S=3 # Restart the viewer after this long with no line (firmware [HEART]s every 1 s)

echo "Logging to $LOG (Ctrl-C to quit)"
trap 'pkill -P $$ 2>/dev/null; echo; exit 0' INT TERM

while true; do
    # The viewer connects itself, so there is no separate "is the target up" check: each extra
    # J-Link connect costs time and rewrites DBGMCU_CR. If the target is off, the viewer prints
    # "Could not connect" and hangs: kill it and retry. When the target loses power the viewer
    # exits: loop and retry.
    # Its stdin never sends anything: the viewer quits on any key, and EOF counts as one.
    # stdbuf: print each line at once instead of buffering it, as it would into a pipe.
    connected=0
    stdbuf -oL JLinkSWOViewerCLExe -device "$DEVICE" -cpufreq "$CPU_HZ" -swofreq "$SWO_HZ" \
        -itmmask 0x1 < <(sleep infinity) 2>&1 |
        while true; do
            # The firmware prints a [HEART] line every second (SHOW_HVC_HEARTBEAT), so silence
            # means the link is dead: after a power cycle the viewer can stay "connected" but
            # receive nothing. Restart it then.
            if ! IFS= read -r -t "$SILENCE_S" line; then
                [ "$connected" = 1 ] && printf '[swo_view] no data for %ss, reconnecting\n' "$SILENCE_S"
                pkill -f JLinkSWOViewerCLExe
                break
            fi
            line="${line%"${line##*[![:space:]]}"}" # Strip trailing spaces and \r
            case "$line" in
            "") ;;
            *"Could not connect"*)
                printf '\r[swo_view] waiting for target...'
                pkill -f JLinkSWOViewerCLExe
                break
                ;;
            *"Target CPU"*)
                connected=1
                echo
                echo "[swo_view] connected: $line"
                ;;
            *SEGGER* | *"****"* | "*"*"*" | *Usage:* | *"stimulus port"* | *"------"* | "  "* | \
                *"Receiving SWO"* | *"Shutting down"*) ;;
            *) printf '%s\n' "$line" | tee -a "$LOG" ;;
            esac
        done
    sleep 0.3
done
