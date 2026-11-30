from api import Board

STATUS_ID = 0x200       # app/mst_defs.h, every main loop
MODULE_VOLT_ID = 0x210  # first group: 4 modules x uint16 mV
MODULE_TEMP_ID = 0x220  # first group: 4 modules x uint16 degC
MODULE_STATUS_ID = 0x230  # first group: 8 modules x 1 byte
# 32 modules (NUM_MODULES): 8 voltage groups, 8 temperature groups, 4 status groups. With
# CAN_STRATEGY_ALL_AT_ONCE false, each main-loop pass sends the next group of each, so a given
# group comes back once every 8 passes.
NUM_DATA_GROUPS, NUM_STATUS_GROUPS = 8, 4
# The emulated ADBMS1818 chain (emulation/devices/adbms1818.py) reads every cell as 3.6 V and every
# thermistor as 25 degC.
CELL_MV, TEMP_DEGC = 3600, 25


def test_boots_without_fault(board: Board):
    board.wait(ms=1000)
    assert board.symbol_at_pc() not in ("Error_Handler", "HardFault_Handler", "IsoSpiErrorHandler_")


def test_status_sent_after_init(board: Board):
    board.wait(ms=2000)  # INIT_FAULT_HOLD_DURATION_MS
    board.can.wait_for(STATUS_ID, within_ms=1000)


def test_reports_module_voltages_and_temperatures(board: Board):
    board.wait(ms=2000)  # init hold, then NUM_INIT_MAINLOOPS before module data is sent
    volts = board.can.wait_for(MODULE_VOLT_ID, within_ms=3000)
    # Temperature group 0 is queued right after voltage group 0, in the same pass. wait_for() only
    # counts frames sent after it is called, so read it from the frames already sent instead: the
    # next one is a whole round-robin cycle (8 passes) away.
    board.wait(ms=10)
    temps = board.can.sent(MODULE_TEMP_ID)[-1]
    assert temps.time_ms >= volts.time_ms  # from that same pass, not an older one
    assert [int.from_bytes(volts.data[i:i + 2], "little") for i in range(0, 8, 2)] == [CELL_MV] * 4
    assert [int.from_bytes(temps.data[i:i + 2], "little") for i in range(0, 8, 2)] == [TEMP_DEGC] * 4
    assert board.symbol_at_pc() != "IsoSpiErrorHandler_"


def test_round_robin_sends_every_module_group(board: Board):
    """Every voltage, temperature and status group goes out, not just the first.
    Regression test: CAN_NUM_DATA_GROUPS had no parentheses, so `(idx + 1U) % CAN_NUM_DATA_GROUPS`
    expanded to `((idx + 1U) % 32) / 4`, which is always 0, and only group 0 was ever sent."""
    board.wait(ms=2000)  # init hold
    board.can.wait_for(MODULE_VOLT_ID + NUM_DATA_GROUPS - 1, within_ms=4000)  # last group: full cycle
    board.wait(ms=10)  # the rest of that pass's frames
    sent_ids = {frame.can_id for frame in board.can.sent()}
    for first_id, count in ((MODULE_VOLT_ID, NUM_DATA_GROUPS), (MODULE_TEMP_ID, NUM_DATA_GROUPS),
                            (MODULE_STATUS_ID, NUM_STATUS_GROUPS)):
        missing = [f"0x{first_id + i:X}" for i in range(count) if first_id + i not in sent_ids]
        assert not missing, f"groups never sent: {missing}"
