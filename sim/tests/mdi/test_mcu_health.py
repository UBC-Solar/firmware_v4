from api import Board

MDI_DIAGNOSTIC_FLAGS_CAN_ID = 0x501  # [flags][TEC][REC]
MDI_MCU_HEALTH_CAN_ID = 0x503  # [Vdd mV LE][temp C LE], every 1000 ms (app/diagnostic.c)
DIAGNOSTIC_BURST = (0x500, 0x502, MDI_MCU_HEALTH_CAN_ID, MDI_DIAGNOSTIC_FLAGS_CAN_ID)

MCU_UNDER_VOLTAGE = 1 << 5  # app/diagnostic.h MdiDiagnosticFlags
MCU_OVER_TEMP = 1 << 6
MCU_ADC_READ_FAIL = 1 << 7

ADC_CHANNEL_TEMPSENSOR = 16
ADC_CHANNEL_VREFINT = 17  # Vdd_mV = 1200 * 4095 / raw (driver/mcu_health_driver.c)


def set_mcu(board: Board, vrefint_raw: int, temp_raw: int):
    board.adc.set(1, ADC_CHANNEL_VREFINT, raw=vrefint_raw)
    board.adc.set(1, ADC_CHANNEL_TEMPSENSOR, raw=temp_raw)


def next_health_and_flags(board: Board):
    """The first burst after set_mcu() may have sampled old values: skip it, return the next."""
    board.can.wait_for(MDI_MCU_HEALTH_CAN_ID, within_ms=1100)
    health = board.can.wait_for(MDI_MCU_HEALTH_CAN_ID, within_ms=1100)
    # 0x501 follows 0x503 within the same burst, often in the same sim step, and wait_for()
    # only counts frames captured after it is called, so pick it out of what was already sent
    board.wait(ms=10)
    flags = next(
        f for f in board.can.sent(MDI_DIAGNOSTIC_FLAGS_CAN_ID) if f.time_ms >= health.time_ms
    ).data[0]
    vdd = int.from_bytes(health.data[0:2], "little")
    temp = int.from_bytes(health.data[2:4], "little", signed=True)
    return vdd, temp, flags


def test_nominal_vdd_and_temp(board: Board):
    set_mcu(board, vrefint_raw=1489, temp_raw=1775)  # 3300 mV; 1430 mV sense = V25 -> 25 C
    vdd, temp, flags = next_health_and_flags(board)
    assert (vdd, temp) == (3300, 25)
    assert not flags & (MCU_UNDER_VOLTAGE | MCU_OVER_TEMP | MCU_ADC_READ_FAIL), f"0x{flags:02x}"


def test_low_vdd_sets_under_voltage_flag(board: Board):
    set_mcu(board, vrefint_raw=1700, temp_raw=1775)  # 2890 mV, below 3000
    vdd, _, flags = next_health_and_flags(board)
    assert vdd == 2890
    assert flags & MCU_UNDER_VOLTAGE, f"0x{flags:02x}"


def test_hot_die_sets_over_temp_flag(board: Board):
    set_mcu(board, vrefint_raw=1489, temp_raw=1427)  # 1149 mV sense -> 90 C, above 85
    _, temp, flags = next_health_and_flags(board)
    assert temp == 90
    assert flags & MCU_OVER_TEMP, f"0x{flags:02x}"


def test_four_frame_burst_drops_nothing(board: Board):
    # bxCAN has 3 Tx mailboxes; the 4th frame (flags) must wait for one, not be dropped
    board.wait(ms=3500)
    counts = {hex(i): len(board.can.sent(i)) for i in DIAGNOSTIC_BURST}
    assert all(n >= 3 for n in counts.values()), counts
