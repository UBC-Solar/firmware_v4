"""DIST faults: what sends it to FAULT, and what FAULT does (every eFuse off, latched)."""

import pytest

from api import Board
from tests.dist.dist_board import (
    DEBUG_LED,
    EFUSE_SETTLE_MS,
    ESTOP,
    FAULT_ID,
    FUSE_PINS,
    HVC_FAULT_ID,
    LV_POWERUP_REQUEST_ID,
    CTRL_PINS,
    all_efuses_off,
    all_efuses_on,
    enter_fault,
    frame_times,
    gaps_ms,
    idle_inputs,
    power_up,
    toggle_times,
    wait_for_efuses_off,
    wait_for_main_loop,
)

# The eFuses whose FAULT pins are monitored. SPARE_MUX is not (test below).
MONITORED_FUSES = ["drd", "mdi", "spare", "spare_ctrl"]

# Renode gap, checked 2026-11-29: a GPIO input edge never reaches the emulated EXTI (no pending
# interrupt in the NVIC), and EXTI_PR reads 0 even after a software trigger, so HAL's
# HAL_GPIO_EXTI_IRQHandler() never calls the callback. The firmware side is set up right (IMR and
# FTSR bits 12-15, AFIO EXTICR4 = port B, IRQ 40 enabled). Fixing it is an emulation/ change.
# strict: once the emulator is fixed these pass, fail as "XPASS", and the marker must go.
NO_EXTI_IN_SIM = pytest.mark.xfail(
    strict=True, reason="Renode doesn't deliver GPIO edges to EXTI (see NO_EXTI_IN_SIM)")


# --- HVC fault message ---

def test_hvc_fault_turns_every_efuse_off(board: Board):
    power_up(board)
    board.wait(ms=500)
    board.can.send(HVC_FAULT_ID, bytes([0x00, 0x00, 0x01]))
    wait_for_efuses_off(board)
    assert all_efuses_off(board)


def test_hvc_fault_message_of_zeros_is_ignored(board: Board):
    power_up(board)
    board.wait(ms=500)
    board.can.send(HVC_FAULT_ID, bytes([0x00, 0x00, 0x00]))
    board.wait(ms=500)
    assert all_efuses_on(board)


def test_hvc_fault_before_power_up_keeps_every_efuse_off(board: Board):
    idle_inputs(board)
    wait_for_main_loop(board)
    board.can.send(HVC_FAULT_ID, bytes([0x80]))
    board.wait(ms=50)
    board.can.send(LV_POWERUP_REQUEST_ID, bytes([0x01]))
    board.wait(ms=500)
    assert all_efuses_off(board)
    assert board.gpio.edges(*CTRL_PINS["drd"]) == []


# --- eFuse FAULT pins ---

@NO_EXTI_IN_SIM
@pytest.mark.parametrize("fuse", MONITORED_FUSES)
def test_efuse_trip_turns_every_efuse_off(board: Board, fuse: str):
    power_up(board)
    board.wait(ms=EFUSE_SETTLE_MS + 300)
    board.gpio.set(*FUSE_PINS[fuse], False)
    wait_for_efuses_off(board)
    assert all_efuses_off(board)


@pytest.mark.parametrize("fuse", MONITORED_FUSES)
def test_efuse_fault_pin_already_low_faults_once_settled(board: Board, fuse: str):
    # Differs from main: main only saw falling edges, so a pin already low never faulted.
    on_at = power_up(board)
    board.gpio.set(*FUSE_PINS[fuse], False)  # Falls before the check is armed
    off_at = wait_for_efuses_off(board, within_ms=EFUSE_SETTLE_MS + 50)
    assert EFUSE_SETTLE_MS - 5 <= off_at - on_at <= EFUSE_SETTLE_MS + 20, off_at - on_at
    assert all_efuses_off(board)


def test_spare_mux_fault_pin_is_not_monitored(board: Board):
    # Current behaviour, kept from main: SPARE_MUX_FUSE (PC6) is never checked.
    # The spare-mux-fault branch changes this.
    power_up(board)
    board.gpio.set(*FUSE_PINS["spare_mux"], False)
    board.wait(ms=EFUSE_SETTLE_MS + 500)
    assert all_efuses_on(board)


def test_efuse_trip_that_clears_while_settling_is_ignored(board: Board):
    # Differs from main on hardware: main recorded the edge and faulted once the settle time was
    # up. (It also passes against main in the sim, only because the sim has no pin interrupts.)
    power_up(board)
    board.wait(ms=50)
    board.gpio.set(*FUSE_PINS["mdi"], False)
    board.wait(ms=50)
    board.gpio.set(*FUSE_PINS["mdi"], True)
    board.wait(ms=EFUSE_SETTLE_MS + 500)
    assert all_efuses_on(board)


# --- ESTOP ---

def test_estop_is_ignored_while_ignore_estop_is_on(board: Board):
    # IGNORE_ESTOP is true in dist_defs.h (bench override, kept from main's BENCHTOP_TESTING)
    power_up(board)
    board.wait(ms=300)
    board.gpio.set(*ESTOP, False)
    board.wait(ms=500)
    assert all_efuses_on(board)


# --- FAULT state ---

# DIST fault message bits, sunlink DBC DISTFault (LSB first)
FAULT_BITS = {"drd": 0x01, "mdi": 0x02, "spare": 0x04, "spare_ctrl": 0x08, "estop": 0x10,
              "hvc": 0x20}


def fault_bytes_after(board: Board, after_ms: float) -> set[bytes]:
    return {f.data for f in board.can.sent(FAULT_ID) if f.time_ms >= after_ms}


def test_fault_message_all_zero_every_200ms_before_a_fault(board: Board):
    power_up(board)
    board.wait(ms=1500)
    frames = board.can.sent(FAULT_ID)
    assert {f.data for f in frames} == {bytes([0x00])}, frames
    gaps = gaps_ms([f.time_ms for f in frames])
    assert len(gaps) >= 6 and all(195 <= g <= 205 for g in gaps), gaps


def test_fault_message_sent_every_200ms_in_fault(board: Board):
    off_at = enter_fault(board)
    board.wait(ms=1100)
    gaps = gaps_ms(frame_times(board, FAULT_ID))
    assert all(195 <= g <= 205 for g in gaps), gaps  # Same rhythm before and after the fault
    assert fault_bytes_after(board, off_at) == {bytes([FAULT_BITS["drd"]])}


@pytest.mark.parametrize("fuse", MONITORED_FUSES)
def test_fault_message_names_the_efuse(board: Board, fuse: str):
    off_at = enter_fault(board, fuse)
    board.wait(ms=500)
    assert fault_bytes_after(board, off_at) == {bytes([FAULT_BITS[fuse]])}


def test_fault_message_names_the_hvc_fault(board: Board):
    power_up(board)
    board.wait(ms=300)
    board.can.send(HVC_FAULT_ID, bytes([0x01]))
    off_at = wait_for_efuses_off(board)
    board.wait(ms=500)
    assert fault_bytes_after(board, off_at) == {bytes([FAULT_BITS["hvc"]])}


def test_fault_message_keeps_the_causes_from_entering_fault(board: Board):
    # The HVC faults because the DIST did and says so: that must not show up as a cause
    off_at = enter_fault(board, "mdi")
    board.can.send(HVC_FAULT_ID, bytes([0x02]))
    board.wait(ms=1000)
    assert fault_bytes_after(board, off_at) == {bytes([FAULT_BITS["mdi"]])}


def test_debug_led_blinks_every_200ms_in_fault(board: Board):
    off_at = enter_fault(board)
    board.wait(ms=1100)
    gaps = gaps_ms(toggle_times(board, DEBUG_LED, after_ms=off_at))
    assert len(gaps) >= 4 and all(195 <= g <= 205 for g in gaps), gaps


def test_fault_is_latched_until_reset(board: Board):
    enter_fault(board, "drd")
    board.gpio.set(*FUSE_PINS["drd"], True)               # The eFuse recovers
    board.can.send(LV_POWERUP_REQUEST_ID, bytes([0x01]))  # and the HVC asks again
    board.wait(ms=1000)
    assert all_efuses_off(board)
    assert len(frame_times(board, FAULT_ID)) >= 4         # Still sending the fault
