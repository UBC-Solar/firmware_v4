"""HVC handling of the DIST fault message (0x3A1): only a non-zero one faults the HVC.

The DIST sends 0x3A1 every 200 ms in every state, all zero until it faults, then one bit per cause
(sunlink DBC DISTFault).
"""

from api import Board

STATE_ID = 0x324       # app/can_messages.h, data[0] = g_state, every 200 ms
FAULT_ID = 0x321       # 3 bytes of fault flags (SendFaults() in app/can_messages.c)
DIST_FAULT_ID = 0x3A1
DIST_FAULT_BIT = 0x02  # 0x321 byte 0 bit 1 (DistFaultFlag)


def latest_faults(board: Board) -> bytes:
    return board.can.wait_for(FAULT_ID, within_ms=300).data


def send_dist_fault_every_200ms(board: Board, data: bytes, count: int):
    for _ in range(count):
        board.can.send(DIST_FAULT_ID, data)
        board.wait(ms=200)


def test_all_zero_dist_fault_message_is_ignored(board: Board):
    board.can.wait_for(STATE_ID, within_ms=300)  # CAN is running
    send_dist_fault_every_200ms(board, bytes([0x00]), count=5)
    assert not latest_faults(board)[0] & DIST_FAULT_BIT


def test_dist_fault_message_with_no_data_is_ignored(board: Board):
    board.can.wait_for(STATE_ID, within_ms=300)
    send_dist_fault_every_200ms(board, b"", count=3)
    assert not latest_faults(board)[0] & DIST_FAULT_BIT


def test_non_zero_dist_fault_message_faults_the_hvc(board: Board):
    board.can.wait_for(STATE_ID, within_ms=300)
    send_dist_fault_every_200ms(board, bytes([0x00]), count=2)
    board.can.send(DIST_FAULT_ID, bytes([0x04]))  # SPARE eFuse
    board.wait(ms=50)
    assert latest_faults(board)[0] & DIST_FAULT_BIT
