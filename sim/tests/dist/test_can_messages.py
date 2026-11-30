"""DIST periodic CAN messages: timing and byte layout (sunlink dbc/cascadia.dbc, DIST messages)."""

import pytest

from api import Board
from tests.dist.dist_board import (
    ADC_CHANNELS,
    BRANCH_NUMBER_ID,
    COMMIT_HASH_ID,
    HEARTBEAT_ID,
    LV_CURRENTS_ID,
    TEL_CURRENT_ID,
    frame_times,
    gaps_ms,
    idle_inputs,
)

EFUSE_ORDER = ["drd", "mdi", "spare_ctrl", "spare_mux", "spare"]  # LV_CURRENTS byte order


def set_all_adc(board: Board, raw: int):
    for channel in ADC_CHANNELS.values():
        board.adc.set(1, channel, raw=raw)


def first_frame(board: Board, can_id: int):
    frames = board.can.sent(can_id)
    assert frames, f"no 0x{can_id:03X} sent"
    return frames[0]


def test_heartbeat_counts_up_by_one_msb_first(board: Board):
    idle_inputs(board)
    board.wait(ms=2600)
    frames = board.can.sent(HEARTBEAT_ID)
    assert all(len(f.data) == 4 for f in frames)
    counts = [int.from_bytes(f.data, "big") for f in frames]
    assert counts == list(range(counts[0], counts[0] + len(counts))) and len(counts) >= 4, counts


@pytest.mark.parametrize("can_id", [LV_CURRENTS_ID, TEL_CURRENT_ID, BRANCH_NUMBER_ID,
                                    COMMIT_HASH_ID])
def test_sent_every_1000ms(board: Board, can_id: int):
    idle_inputs(board)
    board.wait(ms=4100)
    gaps = gaps_ms(frame_times(board, can_id))
    assert len(gaps) >= 3 and all(990 <= g <= 1010 for g in gaps), gaps


def test_branch_number_and_commit_hash_layout(board: Board):
    idle_inputs(board)
    board.wait(ms=1100)
    assert first_frame(board, BRANCH_NUMBER_ID).data == bytes([1])  # DIST_BRANCH_NUMBER
    assert len(first_frame(board, COMMIT_HASH_ID).data) == 5        # 4 hash bytes + dirty bit


# Expected bytes are the firmware's float maths replayed in single precision.
# Each eFuse byte is the current in 5 mA steps, rounded down; MDI has a 7500 ohm RILM, the others
# 910 ohm with the bench correction. TEL is whole mA, rounded to nearest, MSB first.
@pytest.mark.parametrize("raw, ohm_910, mdi, tel_ma", [
    (0,    0,   0,   0),     # TEL reads negative: packs as 0
    (100,  28,  3,   0),
    (400,  113, 13,  181),
    (2048, 255, 67,  3501),  # 910 ohm channels saturate at 255 (1275 mA)
    (4095, 255, 134, 7625),
])
def test_currents_layout(board: Board, raw: int, ohm_910: int, mdi: int, tel_ma: int):
    idle_inputs(board)
    set_all_adc(board, raw)
    board.wait(ms=1100)
    expected = [mdi if name == "mdi" else ohm_910 for name in EFUSE_ORDER]
    assert list(first_frame(board, LV_CURRENTS_ID).data) == expected
    assert first_frame(board, TEL_CURRENT_ID).data == tel_ma.to_bytes(2, "big")


def test_each_current_in_its_own_byte(board: Board):
    idle_inputs(board)
    raws = {"drd": 100, "mdi": 4095, "spare_ctrl": 200, "spare_mux": 400, "spare": 0, "tel": 400}
    for name, raw in raws.items():
        board.adc.set(1, ADC_CHANNELS[name], raw=raw)
    board.wait(ms=1100)
    assert list(first_frame(board, LV_CURRENTS_ID).data) == [28, 134, 57, 113, 0]
    assert first_frame(board, TEL_CURRENT_ID).data == (181).to_bytes(2, "big")
