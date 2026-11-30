"""DIST pins, CAN IDs and helpers shared by the DIST tests (not a test file).

The tests only use pins and CAN frames, not firmware variables, so they run against any DIST build
that keeps the same pins and messages.
"""

from api import Board

# ==== CAN IDs (firmware/components/dist/app/can_messages.h) ====
# Sent by the DIST
HEARTBEAT_ID = 0x3A0
FAULT_ID = 0x3A1
LV_POWERUP_ACK_ID = 0x3A2
LV_CURRENTS_ID = 0x3A3
BRANCH_NUMBER_ID = 0x3A4
COMMIT_HASH_ID = 0x3A5
TEL_CURRENT_ID = 0x3A6

# Sent by the HVC
HVC_FAULT_ID = 0x321
LV_POWERUP_REQUEST_ID = 0x323

# ==== Pins (firmware/components/dist/cube/Core/Inc/main.h) ====
ESTOP = ("C", 0)      # Active-low input
DEBUG_LED = ("C", 9)  # Output

# eFuse enable outputs: high turns the eFuse's output on
CTRL_PINS = {
    "spare_mux": ("A", 8),
    "spare_ctrl": ("A", 10),
    "mdi": ("A", 11),
    "drd": ("A", 12),
}

# eFuse FAULT inputs: open-drain, active-low, pulled up on the board
FUSE_PINS = {
    "drd": ("B", 12),
    "mdi": ("B", 13),
    "spare_ctrl": ("B", 14),
    "spare": ("B", 15),
    "spare_mux": ("C", 6),
}

# ==== ADC1 channels (firmware/components/dist/driver/adc_driver.c) ====
ADC_CHANNELS = {
    "drd": 14,
    "mdi": 7,
    "spare_ctrl": 6,
    "spare_mux": 5,
    "spare": 4,
    "tel": 15,
}

EFUSE_SETTLE_MS = 200  # dist_defs.h


def idle_inputs(board: Board):
    """Drive every active-low input to its idle (high) level.

    Renode doesn't model the board's pull-ups, so pins start low, which reads as ESTOP pressed and
    every eFuse tripped. Call before the first wait.
    """
    board.gpio.set(*ESTOP, True)
    for pin in FUSE_PINS.values():
        board.gpio.set(*pin, True)


def wait_for_main_loop(board: Board) -> float:
    """Run until the DIST main loop is running (its first heartbeat); return that time.

    CAN frames sent to the board before this are lost: CAN isn't started yet.
    """
    return board.can.wait_for(HEARTBEAT_ID, within_ms=1000).time_ms


def efuses_on(board: Board) -> dict[str, bool]:
    """Level of every eFuse enable output, by eFuse."""
    return {name: board.gpio.get(*pin) for name, pin in CTRL_PINS.items()}


def all_efuses_on(board: Board) -> bool:
    return all(efuses_on(board).values())


def all_efuses_off(board: Board) -> bool:
    return not any(efuses_on(board).values())


def power_up(board: Board) -> float:
    """Boot with idle inputs, send the HVC's LV power-up request, and run until the eFuses are on.

    Returns the time the DRD eFuse turned on.
    """
    idle_inputs(board)
    wait_for_main_loop(board)
    board.can.send(LV_POWERUP_REQUEST_ID, bytes([0x01]))
    return board.gpio.wait_for(*CTRL_PINS["drd"], high=True, within_ms=50)


def wait_for_efuses_off(board: Board, within_ms: float = 20) -> float:
    """Run until the eFuses turn off (FAULT); return the time the DRD eFuse turned off."""
    return board.gpio.wait_for(*CTRL_PINS["drd"], high=False, within_ms=within_ms)


def enter_fault(board: Board, fuse: str = "drd") -> float:
    """Power up with one eFuse's FAULT pin held low, so the DIST faults once the eFuses settle.

    Uses the FAULT pin level the FSM reads when it arms the eFuse check, not a pin interrupt,
    because the sim doesn't deliver pin interrupts yet (NO_EXTI_IN_SIM, test_faults.py).
    Returns the time the eFuses turned off.
    """
    power_up(board)
    board.gpio.set(*FUSE_PINS[fuse], False)
    return wait_for_efuses_off(board, within_ms=EFUSE_SETTLE_MS + 50)


def gaps_ms(times: list[float]) -> list[float]:
    """Time between each pair of consecutive events."""
    return [b - a for a, b in zip(times, times[1:])]


def frame_times(board: Board, can_id: int) -> list[float]:
    return [f.time_ms for f in board.can.sent(can_id)]


def toggle_times(board: Board, pin: tuple[str, int], after_ms: float = 0.0) -> list[float]:
    """Times the pin changed level, from after_ms on."""
    return [e.time_ms for e in board.gpio.edges(*pin) if e.time_ms >= after_ms]
