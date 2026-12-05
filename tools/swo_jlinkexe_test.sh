#!/usr/bin/env bash
# Experiment: one long-running JLinkExe captures SWO with SWOStart/SWOView.
# Question it answers: does the J-Link keep capturing when the board loses power and comes back?
# Start with the board ON. Close every other J-Link program first (JLinkExe, SWO viewer).
# Then power-cycle the board and see whether the [INIT] lines appear. Ctrl-C to quit.
set -u
{
    printf 'connect\n'
    printf 'SWOStart 2000000\n'
    printf 'SWOView\n'
    sleep infinity # keep stdin open: JLinkExe would read EOF as "exit"
} | JLinkExe -device STM32F103RC -if SWD -speed 4000 -NoGui 1
