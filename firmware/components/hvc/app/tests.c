/**
 * @file tests.c
 * @brief HVC hardware tests (run instead of the FSM) and bench override code (run with the FSM).
 *
 * Two separate features, each switched on in hvc_defs.h and explained in its section below:
 *   HARDWARE TESTS:  small programs that replace the FSM to check one part (HVC_TEST).
 *   BENCH OVERRIDES: let the real FSM run on the bench by faking missing boards (FAKE_*,
 *                    IGNORE_*).
 * With everything off (as when flashing for real), nothing here changes what the HVC does.
 */

#include "tests.h"

// Standard library
#include <stdbool.h>

// HAL and CubeMX
#include "main.h" // Pin names

// Drivers
#include "can_driver.h"
#include "gpio_driver.h"

// Runtime
#include "shunt_runtime.h"

// HVC app
#include "can_messages.h"
#include "debug_output.h"
#include "fsm.h"
#include "hvc_defs.h"

// True if any part of MST is faked
#define FAKE_MST_ANY (FAKE_MST_FAULT_PIN || FAKE_MST_HEARTBEAT || FAKE_MST_PACK_VOLTAGE)

// True if any part of DIST is faked
#define FAKE_DIST_ANY (FAKE_DIST_HEARTBEAT || FAKE_DIST_LV_POWERUP_ACK)

// True if a fake measures time from its fake board's start (TimeSince())
#define USES_TIME_SINCE                                                                           \
    (FAKE_MST_FAULT_PIN || (FAKE_MST_HEARTBEAT && (FAKE_MST_HEARTBEAT_STOP_AFTER_MS > 0)) ||      \
     (FAKE_TEL_HEARTBEAT && (FAKE_TEL_HEARTBEAT_STOP_AFTER_MS > 0)) ||                           \
     (FAKE_DIST_HEARTBEAT && (FAKE_DIST_HEARTBEAT_STOP_AFTER_MS > 0)))

// Hardware tests: only the picked test is compiled
#if (HVC_TEST != TEST_NONE)
static void PrintTestStart(const char *test_name);
#endif // (HVC_TEST != TEST_NONE)
#if (HVC_TEST == TEST_UNIT_SHUNT)
static void TestUnitShunt(void);
#endif // (HVC_TEST == TEST_UNIT_SHUNT)
#if (HVC_TEST == TEST_INT_CAN)
static void TestIntCan(void);
static void SendDebugCanMessage(void);
#endif // (HVC_TEST == TEST_INT_CAN)

// Bench overrides: helpers
#if USES_TIME_SINCE
static uint32_t TimeSince(uint32_t start_tick);
#endif // USES_TIME_SINCE

// Bench overrides: MST fake parts, compiled only when switched on
#if FAKE_MST_FAULT_PIN
static GPIO_PinState FakeMstFaultPin(void);
#if (FAKE_MST_FAULT_AFTER_MS > 0)
static void FakeMstFaultCall(void);
#endif // (FAKE_MST_FAULT_AFTER_MS > 0)
#endif // FAKE_MST_FAULT_PIN
#if FAKE_MST_HEARTBEAT
static void FakeMstHeartbeat(void);
#endif // FAKE_MST_HEARTBEAT
#if FAKE_MST_PACK_VOLTAGE
static void FakeMstPackVoltage(void);
#endif // FAKE_MST_PACK_VOLTAGE

// Bench overrides: MST hooks
static bool IsFakedMstCanId(uint16_t id);
static void BlockMstPinInterrupts(void);
static void FakeMstInputs(void);
static bool PrintMstOverrides(void);

// Bench overrides: TEL fake parts, compiled only when switched on
#if FAKE_TEL_HEARTBEAT
static void FakeTelHeartbeat(void);
#endif // FAKE_TEL_HEARTBEAT

// Bench overrides: TEL hooks
static bool IsFakedTelCanId(uint16_t id);
static void FakeTelInputs(void);
static bool PrintTelOverrides(void);

// Bench overrides: DIST fake parts, compiled only when switched on
#if FAKE_DIST_HEARTBEAT
static void FakeDistHeartbeat(void);
#endif // FAKE_DIST_HEARTBEAT
#if FAKE_DIST_LV_POWERUP_ACK
static void FakeDistLvPowerupAck(void);
#endif // FAKE_DIST_LV_POWERUP_ACK

// Bench overrides: DIST hooks
static bool IsFakedDistCanId(uint16_t id);
static void FakeDistInputs(void);
static bool PrintDistOverrides(void);

// Bench overrides: IMD hooks
static void BlockImdPinInterrupts(void);
static void FakeImdInputs(void);
static bool PrintImdOverrides(void);

// Bench overrides: HVC fake parts and hooks
#if FAKE_PRECHARGE_VOLTAGE
static void FakePrechargeVoltage(void);
#endif // FAKE_PRECHARGE_VOLTAGE
static void BlockHvcPinInterrupts(void);
static void FakeHvcInputs(void);
static bool PrintHvcOverrides(void);

// ==== Hardware tests ====
// Code for the hardware tests (hvc_defs.h): small programs that run INSTEAD of the FSM.
// HVC_TEST picks one, and TESTS_RunSelected() runs it.
// Grouped like hvc_defs.h: unit tests, then integration tests.
// Each test is named after its TEST_* value, and only the picked test is compiled.
// Only TESTS_RunSelected() is called from outside (HVC_Main()).

// --- Entry point ---

/**
 * @brief Runs the test HVC_TEST picks. Call from HVC_Main() every pass, in place of the FSM.
 *
 * Does nothing with TEST_NONE: HVC_Main() runs the FSM instead.
 */
void TESTS_RunSelected(void) {
    // To add a test: add its #elif branch, with its PrintTestStart() and its call
#if (HVC_TEST == TEST_UNIT_SHUNT)
    PrintTestStart("TEST_UNIT_SHUNT");
    TestUnitShunt();
#elif (HVC_TEST == TEST_INT_CAN)
    PrintTestStart("TEST_INT_CAN");
    TestIntCan();
#endif // HVC_TEST
}

// --- Helpers ---

#if (HVC_TEST != TEST_NONE)
/**
 * @brief Prints which hardware test is running, on the first call only.
 *
 * Called by TESTS_RunSelected() every pass, so the line prints once, on the first pass.
 *
 * @param test_name The test's TEST_* name.
 */
static void PrintTestStart(const char *test_name) {
    static bool printed = false;

    if (!printed) {
        printed = true;
        PRINT_TEST("%s runs instead of the FSM", test_name);
    }
}
#endif // (HVC_TEST != TEST_NONE)

// --- Unit tests ---

#if (HVC_TEST == TEST_UNIT_SHUNT)
/**
 * @brief Shunt unit test (TEST_UNIT_SHUNT): reads the shunt voltage on a timer and prints it.
 *
 * The interval is TEST_UNIT_SHUNT_INTERVAL_MS.
 * Prints the shunt voltage and current after each read.
 * Called by TESTS_RunSelected().
 */
static void TestUnitShunt(void) {
    static uint32_t last_read_ms = 0;

    if (FSM_TimerElapsed(TEST_UNIT_SHUNT_INTERVAL_MS, &last_read_ms)) {
        SHUNT_ReadShuntVoltage();
        PRINT_TEST("shunt %ld nV, %ld mA", (long)SHUNT_GetShuntVoltage_nV(),
                   (long)SHUNT_GetShuntCurrent_mA());
    }
}
#endif // (HVC_TEST == TEST_UNIT_SHUNT)

// --- Integration tests ---

#if (HVC_TEST == TEST_INT_CAN)
/**
 * @brief Sends a fixed debug message for the CAN integration test (TEST_INT_CAN).
 *
 * Uses ID 0x42, the same debug ID as MST and DIST.
 * Called by TestIntCan().
 */
static void SendDebugCanMessage(void) {
    CAN_TxMessage_t tx_message = {0};

    tx_message.tx_header.StdId = 0x42U;
    tx_message.tx_header.DLC = 8;

    tx_message.data[0] = 1;

    CAN_QueueTxMessage(&tx_message);
    PRINT_TEST("debug CAN message sent");
}

/**
 * @brief CAN integration test (TEST_INT_CAN): powers DIST and sends a debug CAN message on a
 *        timer.
 *
 * The interval is TEST_INT_CAN_INTERVAL_MS.
 * Does not block, so the main loop keeps refreshing the watchdog.
 * Called by TESTS_RunSelected().
 */
static void TestIntCan(void) {
    static uint32_t last_send_ms = 0;

    GPIO_Write(DIST_CTRL_GPIO_Port, DIST_CTRL_Pin, GPIO_PIN_SET);

    if (FSM_TimerElapsed(TEST_INT_CAN_INTERVAL_MS, &last_send_ms)) {
        SendDebugCanMessage();
    }
}
#endif // (HVC_TEST == TEST_INT_CAN)

// ==== Bench overrides ====
// Code for the bench overrides (hvc_defs.h).
// Runs with the FSM, and does nothing during a hardware test.
// Only fakes inputs the FSM reads.
// Faking a board part takes two steps:
//   1. Block the real part, once at startup: its CAN IDs and pin interrupts
//      arrive on their own, at any time.
//   2. Write the fake into g_shared every pass, after the real reads.
// Each board has up to 4 hooks, only the ones it needs, called by the entry points:
//   IsFaked<Board>CanId()           CAN IDs to block
//   Block<Board>PinInterrupts()     pin interrupts to turn off
//   Fake<Board>Inputs()             fake values to write this pass
//   Print<Board>Overrides()         [BENCH] line for each override on, at startup
// Grouped by board like hvc_defs.h: MST, TEL, DIST, IMD, HVC.
// Only the entry points are called from outside (HVC_Init(), HVC_Main(), and DEBUG_Output_Init()).

// --- Entry points ---

/**
 * @brief Copies the CAN IDs that are not faked into kept_ids. Call once from HVC_Init(), on
 *        CAN_RX_IDS, before CAN_InitFilterList().
 *
 * The RX filters are then set from kept_ids, so a faked part's real messages are never received and
 * a connected real board does not mix with the fake.
 * Also removes the IDs of ignored faults (IGNORE_DIST_FAULT).
 * Keeps the order of the IDs.
 * Removes nothing during a hardware test.
 *
 * @param ids      CAN IDs to filter (not changed).
 * @param count    Number of IDs in ids.
 * @param kept_ids Gets the IDs that are not faked. Must have room for count IDs.
 * @return Number of IDs written to kept_ids.
 */
size_t TESTS_BenchRemoveFakedCanIds(const uint16_t *ids, size_t count, uint16_t *kept_ids) {
    size_t kept = 0U;

    for (size_t i = 0U; i < count; i++) {
        // Bench overrides do nothing during a hardware test
        bool faked = (HVC_TEST == TEST_NONE) &&
                     (IsFakedMstCanId(ids[i]) || IsFakedTelCanId(ids[i]) ||
                      IsFakedDistCanId(ids[i]));

        if (!faked) {
            kept_ids[kept] = ids[i];
            kept++;
        }
    }
    return kept;
}

/**
 * @brief Turns off the real pin interrupts of faked or ignored board parts. Call once from
 *        HVC_Init().
 *
 * A pin interrupt sets its fault flag on its own, so a fake in g_shared.pins cannot stop it.
 * Turns off nothing during a hardware test.
 */
void TESTS_BenchBlockFakedPinInterrupts(void) {
    if (HVC_TEST == TEST_NONE) { // Bench overrides do nothing during a hardware test
        BlockMstPinInterrupts();
        BlockImdPinInterrupts();
        BlockHvcPinInterrupts();
    }
}

/**
 * @brief Writes this pass's fake inputs for every board part faked. Call from HVC_Main() every
 *        pass, after the ADC and pin reads and before the FSM.
 *
 * The fakes replace the real values in g_shared, so the FSM reads the fakes.
 */
void TESTS_BenchFakeInputs(void) {
    FakeMstInputs();
    FakeTelInputs();
    FakeDistInputs();
    FakeImdInputs();
    FakeHvcInputs();
}

/**
 * @brief Prints a [BENCH] line for every bench override that is on, or that none are. Call
 *        once from DEBUG_Output_Init().
 *
 * Lets you check before flashing for real that every override is off.
 * During a hardware test only says that the overrides do nothing.
 */
void TESTS_BenchPrintOverrides(void) {
    if (HVC_TEST != TEST_NONE) {
        PRINT_BENCH("bench overrides do nothing during a hardware test");
        return;
    }

    bool any_on = false;
    any_on = PrintMstOverrides() || any_on; // Hook first, so every hook runs
    any_on = PrintTelOverrides() || any_on;
    any_on = PrintDistOverrides() || any_on;
    any_on = PrintImdOverrides() || any_on;
    any_on = PrintHvcOverrides() || any_on;

    if (!any_on) {
        PRINT_BENCH("no bench overrides on");
    }
}

// --- Helpers ---

#if USES_TIME_SINCE
/**
 * @brief Time since start_tick, in ms. Unlike FSM_TimerElapsed(), does not restart anything.
 *
 * For checks that measure from one fixed start time, such as every fake MST part measuring from
 * mst_fake_start_ms: restarting that time would restart the whole fake MST.
 *
 * @param start_tick Timestamp (HAL_GetTick()) to measure from.
 * @return ms since start_tick.
 */
static uint32_t TimeSince(uint32_t start_tick) {
    return HAL_GetTick() - start_tick;
}
#endif // USES_TIME_SINCE

// --- MST ---
// Fakes:   FAKE_MST_FAULT_PIN, FAKE_MST_HEARTBEAT, FAKE_MST_PACK_VOLTAGE
// Ignores: IGNORE_MST_FAULT

#if FAKE_MST_ANY
static bool     mst_fake_started  = false; // Set when the FSM first reaches STATE_MST_HANDSHAKE
static uint32_t mst_fake_start_ms = 0;     // When the fake MST started (its "power-up")
#endif // FAKE_MST_ANY

#if FAKE_MST_FAULT_PIN
/**
 * @brief Fake MASTERBOARD_FAULT pin level (FAKE_MST_FAULT_PIN).
 *
 * Reads high for FAKE_MST_INIT_HOLD_MS after the fake MST starts, then low.
 * If FAKE_MST_FAULT_AFTER_MS is not 0, reads high again that long after the hold ends.
 * Reads low before the fake MST starts, like an MST that is not powered yet.
 * Called by FakeMstInputs(), which writes it into g_shared.pins.mst_fault.
 *
 * @return GPIO_PIN_SET (high) or GPIO_PIN_RESET (low).
 */
static GPIO_PinState FakeMstFaultPin(void) {
    if (!mst_fake_started) {
        return GPIO_PIN_RESET;
    }

    uint32_t elapsed_ms = TimeSince(mst_fake_start_ms);

    if (elapsed_ms < FAKE_MST_INIT_HOLD_MS) {
        return GPIO_PIN_SET;
    }
#if (FAKE_MST_FAULT_AFTER_MS > 0)
    if (elapsed_ms >= FAKE_MST_INIT_HOLD_MS + FAKE_MST_FAULT_AFTER_MS) {
        return GPIO_PIN_SET;
    }
#endif // (FAKE_MST_FAULT_AFTER_MS > 0)
    return GPIO_PIN_RESET;
}

#if (FAKE_MST_FAULT_AFTER_MS > 0)
/**
 * @brief Makes the fault call once the fake pin goes high again (FAKE_MST_FAULT_AFTER_MS).
 *
 * Calls FSM_MstFaultCallback() once, the same call the GPIO interrupt makes for the real pin (that
 * interrupt is turned off by BlockMstPinInterrupts()).
 * With IGNORE_MST_FAULT, only prints.
 * Called by FakeMstInputs().
 *
 * Side effects: may set g_fault_flags.mst_fault.
 */
static void FakeMstFaultCall(void) {
    static bool fault_sent = false;

    if (!fault_sent &&
        (TimeSince(mst_fake_start_ms) >= FAKE_MST_INIT_HOLD_MS + FAKE_MST_FAULT_AFTER_MS)) {
        fault_sent = true;
#if IGNORE_MST_FAULT
        PRINT_BENCH("fake MST: fault pin high (ignored: IGNORE_MST_FAULT)");
#else // !IGNORE_MST_FAULT
        PRINT_BENCH("fake MST: fault pin high");
        FSM_MstFaultCallback(g_shared.mst_irq_armed);
#endif // IGNORE_MST_FAULT
    }
}
#endif // (FAKE_MST_FAULT_AFTER_MS > 0)
#endif // FAKE_MST_FAULT_PIN

#if FAKE_MST_HEARTBEAT
/**
 * @brief Passes a fake MST heartbeat to CAN_Messages_HandleRx() every FAKE_MST_HEARTBEAT_PERIOD_MS.
 *
 * Laid out like the real MST's heartbeat.
 * Reports healthy, or a problem if FAKE_MST_UNHEALTHY.
 * Stops for good FAKE_MST_HEARTBEAT_STOP_AFTER_MS after the fake MST starts, if that is not 0.
 * Called by FakeMstInputs().
 *
 * Side effects: through CAN_Messages_HandleRx(), sets g_shared.mst_heartbeat_received and
 * g_shared.mst_healthy.
 */
static void FakeMstHeartbeat(void) {
    static uint32_t last_send_ms = 0;
    static uint32_t heartbeat_count = 0;

#if (FAKE_MST_HEARTBEAT_STOP_AFTER_MS > 0)
    static bool stop_printed = false;

    if (TimeSince(mst_fake_start_ms) >= FAKE_MST_HEARTBEAT_STOP_AFTER_MS) {
        if (!stop_printed) {
            stop_printed = true;
            PRINT_BENCH("fake MST: heartbeat stopped");
        }
        return;
    }
#endif // (FAKE_MST_HEARTBEAT_STOP_AFTER_MS > 0)

    if (!FSM_TimerElapsed(FAKE_MST_HEARTBEAT_PERIOD_MS, &last_send_ms)) {
        return;
    }

    CAN_RxMessage_t heartbeat = {0};
    heartbeat.rx_header.StdId = MST_HEARTBEAT_ID;
    heartbeat.rx_header.IDE = CAN_ID_STD;
    heartbeat.rx_header.RTR = CAN_RTR_DATA;
    heartbeat.rx_header.DLC = 8;
    heartbeat.data[0] = (uint8_t)(heartbeat_count);         // Counter, little-endian
    heartbeat.data[1] = (uint8_t)(heartbeat_count >> 8);
    heartbeat.data[2] = (uint8_t)(heartbeat_count >> 16);
    heartbeat.data[3] = (uint8_t)(heartbeat_count >> 24);
    heartbeat.data[4] = FAKE_MST_UNHEALTHY ? 1U : 0U;       // Status: 0 = healthy
    heartbeat.data[5] = 0;                                  // Status: 0 = healthy
    heartbeat.timestamp = HAL_GetTick();
    CAN_Messages_HandleRx(&heartbeat);
    heartbeat_count++;
}
#endif // FAKE_MST_HEARTBEAT

#if FAKE_MST_PACK_VOLTAGE
/**
 * @brief Passes a fake MST voltage summary to CAN_Messages_HandleRx() every
 *        FAKE_MST_PACK_VOLTAGE_PERIOD_MS.
 *
 * Laid out like the real MST's voltage summary, with FAKE_MST_PACK_VOLTAGE_MV as the pack voltage.
 * Called by FakeMstInputs().
 *
 * Side effects: through CAN_Messages_HandleRx(), writes g_shared.mst_pack_voltage_mv.
 */
static void FakeMstPackVoltage(void) {
    static uint32_t last_send_ms = 0;

    if (!FSM_TimerElapsed(FAKE_MST_PACK_VOLTAGE_PERIOD_MS, &last_send_ms)) {
        return;
    }

    uint32_t pack_mv = (uint32_t)FAKE_MST_PACK_VOLTAGE_MV;
    CAN_RxMessage_t volt_summary = {0};
    volt_summary.rx_header.StdId = MST_VOLT_SUMMARY_ID;
    volt_summary.rx_header.IDE = CAN_ID_STD;
    volt_summary.rx_header.RTR = CAN_RTR_DATA;
    volt_summary.rx_header.DLC = 6;
    volt_summary.data[0] = (uint8_t)(pack_mv);              // Pack voltage (mV), little-endian
    volt_summary.data[1] = (uint8_t)(pack_mv >> 8);
    volt_summary.data[2] = (uint8_t)(pack_mv >> 16);
    volt_summary.data[3] = (uint8_t)(pack_mv >> 24);
    volt_summary.data[4] = 1;                               // Min cell number (not used by HVC)
    volt_summary.data[5] = 1;                               // Max cell number (not used by HVC)
    volt_summary.timestamp = HAL_GetTick();
    CAN_Messages_HandleRx(&volt_summary);
}
#endif // FAKE_MST_PACK_VOLTAGE

/**
 * @brief MST hook: true if id is the CAN ID of a faked MST part.
 *
 * Called by TESTS_BenchRemoveFakedCanIds().
 *
 * @param id CAN ID to check.
 * @return true if FAKE_MST_HEARTBEAT or FAKE_MST_PACK_VOLTAGE fakes this ID.
 */
static bool IsFakedMstCanId(uint16_t id) {
#if FAKE_MST_HEARTBEAT
    if (id == MST_HEARTBEAT_ID) {
        return true;
    }
#endif // FAKE_MST_HEARTBEAT
#if FAKE_MST_PACK_VOLTAGE
    if (id == MST_VOLT_SUMMARY_ID) {
        return true;
    }
#endif // FAKE_MST_PACK_VOLTAGE
    (void)id; // Not used when no MST CAN part is faked
    return false;
}

/**
 * @brief MST hook: turns off the real MASTERBOARD_FAULT interrupt when it is faked or ignored.
 *
 * FAKE_MST_FAULT_PIN: only the fake pin counts.
 * IGNORE_MST_FAULT: a real MST fault never reaches the HVC; the startup handshake still reads the
 * real pin, only the fault is lost.
 * Called by TESTS_BenchBlockFakedPinInterrupts().
 */
static void BlockMstPinInterrupts(void) {
#if FAKE_MST_FAULT_PIN || IGNORE_MST_FAULT
    CLEAR_BIT(EXTI->IMR, MASTERBOARD_FAULT_Pin); // EXTI line n is pin n
#endif // FAKE_MST_FAULT_PIN || IGNORE_MST_FAULT
}

/**
 * @brief MST hook: runs the fake MST parts switched on. Called by TESTS_BenchFakeInputs().
 *
 * The fake MST starts when the FSM first reaches STATE_MST_HANDSHAKE, close to when the real MST
 * would power up.
 * All fake MST times are measured from then.
 * FAKE_MST_FAULT_PIN: every pass, even before the start, writes the fake pin's level over the real
 * one in g_shared.pins.mst_fault, so the FSM reads the fake pin.
 * After the start, each pass:
 *   FAKE_MST_FAULT_PIN:    makes the fault call if the pin goes high again.
 *   FAKE_MST_HEARTBEAT:    sends the heartbeat when its period is up.
 *   FAKE_MST_PACK_VOLTAGE: sends the voltage summary when its period is up.
 * "Sends" means passed to CAN_Messages_HandleRx(): nothing goes on the real CAN bus.
 *
 * Side effects: may write g_shared.pins.mst_fault.
 */
static void FakeMstInputs(void) {
#if FAKE_MST_ANY
    if (!mst_fake_started && (g_state == STATE_MST_HANDSHAKE)) {
        mst_fake_started = true;
        mst_fake_start_ms = HAL_GetTick();
        PRINT_BENCH("fake MST: started");
    }

#if FAKE_MST_FAULT_PIN
    g_shared.pins.mst_fault = FakeMstFaultPin(); // Replaces the real pin's level
#endif // FAKE_MST_FAULT_PIN

    if (!mst_fake_started) {
        return;
    }

#if FAKE_MST_FAULT_PIN && (FAKE_MST_FAULT_AFTER_MS > 0)
    FakeMstFaultCall();
#endif // FAKE_MST_FAULT_PIN && (FAKE_MST_FAULT_AFTER_MS > 0)
#if FAKE_MST_HEARTBEAT
    FakeMstHeartbeat();
#endif // FAKE_MST_HEARTBEAT
#if FAKE_MST_PACK_VOLTAGE
    FakeMstPackVoltage();
#endif // FAKE_MST_PACK_VOLTAGE
#endif // FAKE_MST_ANY
}

/**
 * @brief MST hook: prints a [BENCH] line, with its settings, for each MST override that is on.
 *        Called by TESTS_BenchPrintOverrides().
 *
 * @return true if any MST override is on.
 */
static bool PrintMstOverrides(void) {
    bool any_on = false;

    if (FAKE_MST_FAULT_PIN) {
        any_on = true;
        PRINT_BENCH("FAKE_MST_FAULT_PIN on (high %d ms at start, fault %d ms later, 0 = never)",
                    (int)FAKE_MST_INIT_HOLD_MS, (int)FAKE_MST_FAULT_AFTER_MS);
    }
    if (FAKE_MST_HEARTBEAT) {
        any_on = true;
        PRINT_BENCH("FAKE_MST_HEARTBEAT on (%s, stops after %d ms, 0 = never)",
                    FAKE_MST_UNHEALTHY ? "unhealthy" : "healthy",
                    (int)FAKE_MST_HEARTBEAT_STOP_AFTER_MS);
    }
    if (FAKE_MST_PACK_VOLTAGE) {
        any_on = true;
        PRINT_BENCH("FAKE_MST_PACK_VOLTAGE on (%d mV)", (int)FAKE_MST_PACK_VOLTAGE_MV);
    }
    if (IGNORE_MST_FAULT) {
        any_on = true;
        PRINT_BENCH("IGNORE_MST_FAULT on");
    }
    return any_on;
}

// --- TEL ---
// Fakes:   FAKE_TEL_HEARTBEAT

#if FAKE_TEL_HEARTBEAT
static bool     tel_fake_started  = false; // Set when the FSM first reaches STATE_TEL_STARTUP
static uint32_t tel_fake_start_ms = 0;     // When the fake TEL started (its "power-up")

/**
 * @brief Passes a fake TEL heartbeat to CAN_Messages_HandleRx() every FAKE_TEL_HEARTBEAT_PERIOD_MS.
 *
 * Laid out like the real TEL's heartbeat.
 * Stops for good FAKE_TEL_HEARTBEAT_STOP_AFTER_MS after the fake TEL starts, if that is not 0.
 * Called by FakeTelInputs().
 *
 * Side effects: through CAN_Messages_HandleRx(), sets g_shared.tel_heartbeat_received.
 */
static void FakeTelHeartbeat(void) {
    static uint32_t last_send_ms = 0;
    static uint32_t heartbeat_count = 0;

#if (FAKE_TEL_HEARTBEAT_STOP_AFTER_MS > 0)
    static bool stop_printed = false;

    if (TimeSince(tel_fake_start_ms) >= FAKE_TEL_HEARTBEAT_STOP_AFTER_MS) {
        if (!stop_printed) {
            stop_printed = true;
            PRINT_BENCH("fake TEL: heartbeat stopped");
        }
        return;
    }
#endif // (FAKE_TEL_HEARTBEAT_STOP_AFTER_MS > 0)

    if (!FSM_TimerElapsed(FAKE_TEL_HEARTBEAT_PERIOD_MS, &last_send_ms)) {
        return;
    }

    CAN_RxMessage_t heartbeat = {0};
    heartbeat.rx_header.StdId = TEL_HEARTBEAT_ID;
    heartbeat.rx_header.IDE = CAN_ID_STD;
    heartbeat.rx_header.RTR = CAN_RTR_DATA;
    heartbeat.rx_header.DLC = 4;
    heartbeat.data[0] = (uint8_t)(heartbeat_count);         // Counter, little-endian
    heartbeat.data[1] = (uint8_t)(heartbeat_count >> 8);
    heartbeat.data[2] = (uint8_t)(heartbeat_count >> 16);
    heartbeat.data[3] = (uint8_t)(heartbeat_count >> 24);
    heartbeat.timestamp = HAL_GetTick();
    CAN_Messages_HandleRx(&heartbeat);
    heartbeat_count++;
}
#endif // FAKE_TEL_HEARTBEAT

/**
 * @brief TEL hook: true if id is the CAN ID of a faked TEL part.
 *
 * Called by TESTS_BenchRemoveFakedCanIds().
 *
 * @param id CAN ID to check.
 * @return true if FAKE_TEL_HEARTBEAT fakes this ID.
 */
static bool IsFakedTelCanId(uint16_t id) {
#if FAKE_TEL_HEARTBEAT
    if (id == TEL_HEARTBEAT_ID) {
        return true;
    }
#endif // FAKE_TEL_HEARTBEAT
    (void)id; // Not used when no TEL CAN part is faked
    return false;
}

/**
 * @brief TEL hook: runs the fake TEL parts switched on. Called by TESTS_BenchFakeInputs().
 *
 * The fake TEL starts when the FSM first reaches STATE_TEL_STARTUP, which is when the HVC powers
 * DIST, and DIST powers the real TEL.
 * All fake TEL times are measured from then.
 * After the start, each pass:
 *   FAKE_TEL_HEARTBEAT: sends the heartbeat when its period is up.
 * "Sends" means passed to CAN_Messages_HandleRx(): nothing goes on the real CAN bus.
 */
static void FakeTelInputs(void) {
#if FAKE_TEL_HEARTBEAT
    if (!tel_fake_started && (g_state == STATE_TEL_STARTUP)) {
        tel_fake_started = true;
        tel_fake_start_ms = HAL_GetTick();
        PRINT_BENCH("fake TEL: started");
    }

    if (!tel_fake_started) {
        return;
    }

    FakeTelHeartbeat();
#endif // FAKE_TEL_HEARTBEAT
}

/**
 * @brief TEL hook: prints a [BENCH] line, with its settings, for each TEL override that is on.
 *        Called by TESTS_BenchPrintOverrides().
 *
 * @return true if any TEL override is on.
 */
static bool PrintTelOverrides(void) {
    bool any_on = false;

    if (FAKE_TEL_HEARTBEAT) {
        any_on = true;
        PRINT_BENCH("FAKE_TEL_HEARTBEAT on (stops after %d ms, 0 = never)",
                    (int)FAKE_TEL_HEARTBEAT_STOP_AFTER_MS);
    }
    return any_on;
}

// --- DIST ---
// Fakes:   FAKE_DIST_HEARTBEAT, FAKE_DIST_LV_POWERUP_ACK
// Ignores: IGNORE_DIST_FAULT

#if FAKE_DIST_ANY
static bool     dist_fake_started  = false; // Set when the FSM first reaches STATE_TEL_STARTUP
static uint32_t dist_fake_start_ms = 0;     // When the fake DIST started (its "power-up")
#endif // FAKE_DIST_ANY

#if FAKE_DIST_HEARTBEAT
/**
 * @brief Passes a fake DIST heartbeat to CAN_Messages_HandleRx() every
 *        FAKE_DIST_HEARTBEAT_PERIOD_MS.
 *
 * Laid out like the real DIST's heartbeat.
 * Stops for good FAKE_DIST_HEARTBEAT_STOP_AFTER_MS after the fake DIST starts, if that is not 0.
 * Called by FakeDistInputs().
 *
 * Side effects: through CAN_Messages_HandleRx(), sets g_shared.dist_heartbeat_received.
 */
static void FakeDistHeartbeat(void) {
    static uint32_t last_send_ms = 0;
    static uint32_t heartbeat_count = 0;

#if (FAKE_DIST_HEARTBEAT_STOP_AFTER_MS > 0)
    static bool stop_printed = false;

    if (TimeSince(dist_fake_start_ms) >= FAKE_DIST_HEARTBEAT_STOP_AFTER_MS) {
        if (!stop_printed) {
            stop_printed = true;
            PRINT_BENCH("fake DIST: heartbeat stopped");
        }
        return;
    }
#endif // (FAKE_DIST_HEARTBEAT_STOP_AFTER_MS > 0)

    if (!FSM_TimerElapsed(FAKE_DIST_HEARTBEAT_PERIOD_MS, &last_send_ms)) {
        return;
    }

    CAN_RxMessage_t heartbeat = {0};
    heartbeat.rx_header.StdId = DIST_HEARTBEAT_ID;
    heartbeat.rx_header.IDE = CAN_ID_STD;
    heartbeat.rx_header.RTR = CAN_RTR_DATA;
    heartbeat.rx_header.DLC = 4;
    heartbeat.data[0] = (uint8_t)(heartbeat_count >> 24);   // Counter, big-endian
    heartbeat.data[1] = (uint8_t)(heartbeat_count >> 16);
    heartbeat.data[2] = (uint8_t)(heartbeat_count >> 8);
    heartbeat.data[3] = (uint8_t)(heartbeat_count);
    heartbeat.timestamp = HAL_GetTick();
    CAN_Messages_HandleRx(&heartbeat);
    heartbeat_count++;
}
#endif // FAKE_DIST_HEARTBEAT

#if FAKE_DIST_LV_POWERUP_ACK
/**
 * @brief Passes a fake DIST LV power-up reply to CAN_Messages_HandleRx() every
 *        FAKE_DIST_LV_POWERUP_ACK_PERIOD_MS, only in STATE_LV_POWERUP.
 *
 * Laid out like the real DIST's reply.
 * Only sent in STATE_LV_POWERUP, when the HVC is asking for it.
 * Called by FakeDistInputs().
 *
 * Side effects: through CAN_Messages_HandleRx(), sets g_shared.lv_powerup_received.
 */
static void FakeDistLvPowerupAck(void) {
    static uint32_t last_send_ms = 0;

    if (g_state != STATE_LV_POWERUP) {
        return;
    }
    if (!FSM_TimerElapsed(FAKE_DIST_LV_POWERUP_ACK_PERIOD_MS, &last_send_ms)) {
        return;
    }

    CAN_RxMessage_t lv_powerup_ack = {0};
    lv_powerup_ack.rx_header.StdId = LV_POWERUP_ACK_ID;
    lv_powerup_ack.rx_header.IDE = CAN_ID_STD;
    lv_powerup_ack.rx_header.RTR = CAN_RTR_DATA;
    lv_powerup_ack.rx_header.DLC = 1;
    lv_powerup_ack.data[0] = 0x01;                          // LV boards on
    lv_powerup_ack.timestamp = HAL_GetTick();
    CAN_Messages_HandleRx(&lv_powerup_ack);
}
#endif // FAKE_DIST_LV_POWERUP_ACK

/**
 * @brief DIST hook: true if id is the CAN ID of a faked or ignored DIST part.
 *
 * IGNORE_DIST_FAULT: a real DIST fault message never reaches the HVC.
 * Called by TESTS_BenchRemoveFakedCanIds().
 *
 * @param id CAN ID to check.
 * @return true if FAKE_DIST_HEARTBEAT or FAKE_DIST_LV_POWERUP_ACK fakes this ID, or
 *         IGNORE_DIST_FAULT ignores it.
 */
static bool IsFakedDistCanId(uint16_t id) {
#if FAKE_DIST_HEARTBEAT
    if (id == DIST_HEARTBEAT_ID) {
        return true;
    }
#endif // FAKE_DIST_HEARTBEAT
#if FAKE_DIST_LV_POWERUP_ACK
    if (id == LV_POWERUP_ACK_ID) {
        return true;
    }
#endif // FAKE_DIST_LV_POWERUP_ACK
#if IGNORE_DIST_FAULT
    if (id == DIST_FAULT_ID) {
        return true;
    }
#endif // IGNORE_DIST_FAULT
    (void)id; // Not used when no DIST CAN part is faked or ignored
    return false;
}

/**
 * @brief DIST hook: runs the fake DIST parts switched on. Called by TESTS_BenchFakeInputs().
 *
 * The fake DIST starts when the FSM first reaches STATE_TEL_STARTUP, which is when the HVC powers
 * the real DIST.
 * All fake DIST times are measured from then.
 * After the start, each pass:
 *   FAKE_DIST_HEARTBEAT:      sends the heartbeat when its period is up.
 *   FAKE_DIST_LV_POWERUP_ACK: in STATE_LV_POWERUP, sends the reply when its period is up.
 * "Sends" means passed to CAN_Messages_HandleRx(): nothing goes on the real CAN bus.
 */
static void FakeDistInputs(void) {
#if FAKE_DIST_ANY
    if (!dist_fake_started && (g_state == STATE_TEL_STARTUP)) {
        dist_fake_started = true;
        dist_fake_start_ms = HAL_GetTick();
        PRINT_BENCH("fake DIST: started");
    }

    if (!dist_fake_started) {
        return;
    }

#if FAKE_DIST_HEARTBEAT
    FakeDistHeartbeat();
#endif // FAKE_DIST_HEARTBEAT
#if FAKE_DIST_LV_POWERUP_ACK
    FakeDistLvPowerupAck();
#endif // FAKE_DIST_LV_POWERUP_ACK
#endif // FAKE_DIST_ANY
}

/**
 * @brief DIST hook: prints a [BENCH] line, with its settings, for each DIST override that is on.
 *        Called by TESTS_BenchPrintOverrides().
 *
 * @return true if any DIST override is on.
 */
static bool PrintDistOverrides(void) {
    bool any_on = false;

    if (FAKE_DIST_HEARTBEAT) {
        any_on = true;
        PRINT_BENCH("FAKE_DIST_HEARTBEAT on (stops after %d ms, 0 = never)",
                    (int)FAKE_DIST_HEARTBEAT_STOP_AFTER_MS);
    }
    if (FAKE_DIST_LV_POWERUP_ACK) {
        any_on = true;
        PRINT_BENCH("FAKE_DIST_LV_POWERUP_ACK on");
    }
    if (IGNORE_DIST_FAULT) {
        any_on = true;
        PRINT_BENCH("IGNORE_DIST_FAULT on");
    }
    return any_on;
}

// --- IMD ---
// Ignores: IGNORE_IMD_FAULT
// TODO: IMD: fakes once the IMD board has firmware

/**
 * @brief IMD hook: turns off the real IMD_GPIO_IN interrupt when it is ignored.
 *
 * IGNORE_IMD_FAULT: a real IMD fault never reaches the HVC.
 * Called by TESTS_BenchBlockFakedPinInterrupts().
 */
static void BlockImdPinInterrupts(void) {
#if IGNORE_IMD_FAULT
    CLEAR_BIT(EXTI->IMR, IMD_GPIO_IN_Pin); // EXTI line n is pin n
#endif // IGNORE_IMD_FAULT
}

/**
 * @brief IMD hook: hides the real IMD fault pin when it is ignored. Called by
 *        TESTS_BenchFakeInputs().
 *
 * IGNORE_IMD_FAULT: every pass, writes low over the real pin in g_shared.pins.imd_fault, so the
 * startup pin check (CheckStartupFaultPins(), fsm.c) never sees it high.
 *
 * Side effects: may write g_shared.pins.imd_fault.
 */
static void FakeImdInputs(void) {
#if IGNORE_IMD_FAULT
    g_shared.pins.imd_fault = GPIO_PIN_RESET; // Replaces the real pin's level
#endif // IGNORE_IMD_FAULT
}

/**
 * @brief IMD hook: prints a [BENCH] line for each IMD override that is on.
 *        Called by TESTS_BenchPrintOverrides().
 *
 * @return true if any IMD override is on.
 */
static bool PrintImdOverrides(void) {
    bool any_on = false;

    if (IGNORE_IMD_FAULT) {
        any_on = true;
        PRINT_BENCH("IGNORE_IMD_FAULT on");
    }
    return any_on;
}

// --- HVC ---
// Fakes:   FAKE_PRECHARGE_VOLTAGE
// Ignores: IGNORE_ESTOP, IGNORE_HV_CURRENT_ALERT
// IGNORE_HV_CURRENT_STM_CHECK and IGNORE_DCDC_TEMP have no code here: they set their checks' limits
// in hvc_defs.h.

#if FAKE_PRECHARGE_VOLTAGE
/**
 * @brief Fakes the precharge voltage as charged (FAKE_PRECHARGE_VOLTAGE).
 *
 * Only in STATE_MOTOR_PRECHARGE and STATE_MPPT_PRECHARGE: STATE_OPEN_DISCHARGE_RELAY needs the real
 * (low) motor voltage.
 * Writes exactly the voltage the precharge check needs, so each precharge state exits after
 * its minimum time.
 * CAN also sends this fake voltage, since it reads g_shared.adc.
 * Called by FakeHvcInputs().
 *
 * Side effects: may write g_shared.adc.motor_precharge_mv or mppt_precharge_mv.
 */
static void FakePrechargeVoltage(void) {
    int32_t charged_mv =
        (int32_t)((int64_t)g_shared.mst_pack_voltage_mv * PRECHARGE_PCT_OF_PACK / 100);

    if (g_state == STATE_MOTOR_PRECHARGE) {
        g_shared.adc.motor_precharge_mv = charged_mv;
    }
    if (g_state == STATE_MPPT_PRECHARGE) {
        g_shared.adc.mppt_precharge_mv = charged_mv;
    }
}
#endif // FAKE_PRECHARGE_VOLTAGE

/**
 * @brief HVC hook: turns off the real ESTOP and HV_CURRENT_ALERT interrupts when they are ignored.
 *
 * IGNORE_ESTOP: pressing ESTOP never reaches the HVC, so ESTOP_LED stays off too.
 * IGNORE_HV_CURRENT_ALERT: the shunt monitor's alert never reaches the HVC.
 * Called by TESTS_BenchBlockFakedPinInterrupts().
 */
static void BlockHvcPinInterrupts(void) {
#if IGNORE_ESTOP
    CLEAR_BIT(EXTI->IMR, ESTOP_Pin); // EXTI line n is pin n
#endif // IGNORE_ESTOP
#if IGNORE_HV_CURRENT_ALERT
    CLEAR_BIT(EXTI->IMR, HV_CURRENT_ALERT_Pin);
#endif // IGNORE_HV_CURRENT_ALERT
}

/**
 * @brief HVC hook: runs the fake HVC parts switched on. Called by TESTS_BenchFakeInputs().
 *
 * IGNORE_ESTOP, IGNORE_HV_CURRENT_ALERT: every pass, writes low over the real pin in g_shared.pins,
 * so the startup pin check (CheckStartupFaultPins(), fsm.c) never sees it high.
 *
 * Side effects: may write g_shared.pins.estop or hv_current_alert.
 */
static void FakeHvcInputs(void) {
#if FAKE_PRECHARGE_VOLTAGE
    FakePrechargeVoltage();
#endif // FAKE_PRECHARGE_VOLTAGE
#if IGNORE_ESTOP
    g_shared.pins.estop = GPIO_PIN_RESET; // Replaces the real pin's level
#endif // IGNORE_ESTOP
#if IGNORE_HV_CURRENT_ALERT
    g_shared.pins.hv_current_alert = GPIO_PIN_RESET; // Replaces the real pin's level
#endif // IGNORE_HV_CURRENT_ALERT
}

/**
 * @brief HVC hook: prints a [BENCH] line for each HVC override that is on. Called by
 *        TESTS_BenchPrintOverrides().
 *
 * @return true if any HVC override is on.
 */
static bool PrintHvcOverrides(void) {
    bool any_on = false;

    if (FAKE_PRECHARGE_VOLTAGE) {
        any_on = true;
        PRINT_BENCH("FAKE_PRECHARGE_VOLTAGE on");
    }
    if (IGNORE_ESTOP) {
        any_on = true;
        PRINT_BENCH("IGNORE_ESTOP on");
    }
    if (IGNORE_HV_CURRENT_ALERT) {
        any_on = true;
        PRINT_BENCH("IGNORE_HV_CURRENT_ALERT on");
    }
    if (IGNORE_HV_CURRENT_STM_CHECK) {
        any_on = true;
        PRINT_BENCH("IGNORE_HV_CURRENT_STM_CHECK on (also ignores the shunt read timeout)");
    }
    if (IGNORE_DCDC_TEMP) {
        any_on = true;
        PRINT_BENCH("IGNORE_DCDC_TEMP on");
    }
    return any_on;
}
