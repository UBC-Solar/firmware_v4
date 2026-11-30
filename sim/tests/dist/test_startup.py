"""DIST startup: eFuses stay off until the HVC's LV power-up request, then all turn on."""

from api import Board
from tests.dist.dist_board import (
    CTRL_PINS,
    DEBUG_LED,
    LV_POWERUP_ACK_ID,
    LV_POWERUP_REQUEST_ID,
    all_efuses_off,
    all_efuses_on,
    enter_fault,
    gaps_ms,
    idle_inputs,
    power_up,
    toggle_times,
    wait_for_main_loop,
)


def test_efuses_stay_off_without_lv_powerup_request(board: Board):
    idle_inputs(board)
    board.wait(ms=2000)
    assert all_efuses_off(board)


def test_debug_led_blinks_every_100ms_while_waiting(board: Board):
    idle_inputs(board)
    start = wait_for_main_loop(board)
    board.wait(ms=1000)
    gaps = gaps_ms(toggle_times(board, DEBUG_LED, after_ms=start))
    assert len(gaps) >= 8 and all(95 <= g <= 105 for g in gaps), gaps


def test_lv_powerup_request_turns_every_efuse_on(board: Board):
    power_up(board)
    board.wait(ms=1)
    assert all_efuses_on(board)


def test_efuses_stay_on_and_debug_led_steady_in_normal(board: Board):
    on_at = power_up(board)
    board.wait(ms=2000)
    assert all_efuses_on(board)
    assert board.gpio.get(*DEBUG_LED)
    assert toggle_times(board, DEBUG_LED, after_ms=on_at + 1) == []


def test_lv_powerup_request_without_bit_0_is_ignored(board: Board):
    idle_inputs(board)
    wait_for_main_loop(board)
    board.can.send(LV_POWERUP_REQUEST_ID, bytes([0xFE]))
    board.wait(ms=500)
    assert all_efuses_off(board)


def test_lv_powerup_ack_sent_as_the_efuses_turn_on(board: Board):
    idle_inputs(board)
    wait_for_main_loop(board)
    board.wait(ms=100)  # Away from the periodic ack, so this one can only be the immediate one
    board.can.send(LV_POWERUP_REQUEST_ID, bytes([0x01]))
    on_at = board.gpio.wait_for(*CTRL_PINS["drd"], high=True, within_ms=50)
    board.wait(ms=5)
    acks = [f for f in board.can.sent(LV_POWERUP_ACK_ID) if f.time_ms >= on_at]
    assert acks and acks[0].time_ms - on_at <= 2, acks
    assert acks[0].data == bytes([0x01])


def test_no_lv_powerup_ack_before_the_request(board: Board):
    idle_inputs(board)
    board.wait(ms=2600)
    assert board.can.sent(LV_POWERUP_ACK_ID) == []


def test_lv_powerup_ack_sent_every_500ms_once_the_efuses_are_on(board: Board):
    on_at = power_up(board)
    board.wait(ms=2100)
    acks = board.can.sent(LV_POWERUP_ACK_ID)
    assert all(f.data == bytes([0x01]) for f in acks)
    assert acks[0].time_ms - on_at <= 2, acks  # The immediate one, then every 500 ms
    gaps = gaps_ms([f.time_ms for f in acks])
    assert len(gaps) >= 4 and all(490 <= g <= 510 for g in gaps), gaps


def test_no_lv_powerup_ack_in_fault(board: Board):
    off_at = enter_fault(board)
    board.wait(ms=2000)
    assert [f for f in board.can.sent(LV_POWERUP_ACK_ID) if f.time_ms > off_at] == []
