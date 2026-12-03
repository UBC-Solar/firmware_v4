/**
 * @file fsm.c
 * @brief HVC FSM core: init and run, states, interrupt callbacks, and helpers
 *
 * The FSM takes the HVC from power-up to running.
 * In state order, it: powers DIST and waits for TEL, checks MST, starts the fans, connects the pack
 * (NEG, POS), opens the discharge relay, precharges the motor and MPPT sides, closes LLIM and HLIM,
 * asks DIST to power up the LV boards, then monitors.
 * Any fault goes to STATE_FAULT, which opens every contactor and stays there until a reset.
 *
 * Sections, in order:
 *   GLOBAL VARIABLES:    the HVC-wide variables (types in hvc_types.h).
 *   PUBLIC API:          FSM_Init() and FSM_Run(), called from hvc_main.c.
 *   STATES:              one function per FsmState, in state order.
 *   INTERRUPT CALLBACKS: called from the fault pin interrupts, in fault flag order.
 *   HELPERS:             small functions used by the states and FSM_Run().
 */

#include "fsm.h"

// HAL and CubeMX
#include "stm32f1xx_hal.h"
#include "main.h" // Pin names
#include "tim.h"  // htim4 (fan PWM timer)

// Drivers
#include "gpio_driver.h"
#include "reset_driver.h"

// HVC app
#include "can_messages.h"
#include "debug_output.h"
#include "hvc_defs.h"

// States, in state order
static void Reset(void);
static void TelStartup(void);
static void MstHandshake(void);
static void MstStatusCheck(void);
static void FansPowerup(void);
static void HvConnect(void);
static void OpenDischargeRelay(void);
static void MotorPrecharge(void);
static void MpptPrecharge(void);
static void CloseLlim(void);
static void CloseHlim(void);
static void LvPowerup(void);
static void Monitoring(void);
static void Fault(void);

// Fault, heartbeat, shunt current and reads, DCDC temperature, and supp battery checks
static void CheckStartupFaultPins(void);
static void CheckHeartbeats(void);
static void CheckShuntCurrent(void);
static void CheckShuntReads(void);
static void CheckDcdcTemp(void);
static void CheckSuppVoltage(void);

// Status LEDs
static void BlinkDebugLed(void);

// ==== Global variables ====
// The one variable of each HVC-wide type (types in hvc_types.h).
// Any file that includes fsm.h can use them.
// g_fault_flags and g_warning_flags are volatile because interrupts write them.
// g_state stays volatile to be safe, but only the main loop writes it.
// g_shared marks its interrupt-written fields volatile.

volatile FsmState     g_state;
volatile FaultFlags   g_fault_flags;
volatile WarningFlags g_warning_flags;
SharedData            g_shared;
Ticks                 g_ticks;

// ==== Public API ====
// Called from hvc_main.c: FSM_Init() once at startup, FSM_Run() every pass.

/**
 * @brief Sets the starting FSM state. Call once from HVC_Init().
 *
 * If the last reset was caused by the watchdog, starts in STATE_FAULT with watchdog_fired set;
 * otherwise starts in STATE_RESET.
 *
 * Side effects: writes g_state; may set g_fault_flags.watchdog_fired; clears the reset-cause flags.
 */
void FSM_Init(void) {
    if (RCC->CSR & RCC_CSR_IWDGRSTF) {
        __HAL_RCC_CLEAR_RESET_FLAGS();
        g_fault_flags.watchdog_fired = true;
        g_state = STATE_FAULT;
    } else {
        g_state = STATE_RESET;
    }
}

/**
 * @brief Runs one pass of the FSM. Call from HVC_Main() every pass.
 *
 * In order: prints the debug output (DEBUG_Output_Run(), debug_output.c), checks heartbeat
 * timeouts, the shunt current and reads, and the DCDC temperature, switches to STATE_FAULT if any
 * fault flag is set, sends periodic CAN messages, updates the supp-low LED, blinks DEBUG_LED,
 * saves the state for the reset record (RESET_SaveFsmState(), reset_driver.c), then runs the
 * current state's function.
 *
 * A fault reaches STATE_FAULT one of two ways.
 * A state that finds a fault sets its flag and goes to STATE_FAULT itself, in the same pass.
 * An interrupt only sets a flag; the FSM_AnyFaultActive() check here then moves to STATE_FAULT
 * on the next pass.
 *
 * Side effects: may set heartbeat timeout flags, overcurrent, reverse_current,
 * shunt_read_timeout, or dcdc_overtemp, sets or clears the shunt_stale warning, and may change
 * g_state.
 */
void FSM_Run(void) {
    DEBUG_Output_Run(); // First, so it sees this pass's flags before anything clears them

    CheckHeartbeats();
    CheckShuntCurrent();
    CheckShuntReads();
    CheckDcdcTemp();

    if (FSM_AnyFaultActive()) {
        g_state = STATE_FAULT;
    }

    CAN_Messages_SendAll();
    CheckSuppVoltage();
    BlinkDebugLed();

    // If this pass hangs or crashes, the reset record shows which state it was in
    RESET_SaveFsmState((uint8_t)g_state);

    switch (g_state) {
        case STATE_RESET:
            Reset();
            break;
        case STATE_TEL_STARTUP:
            TelStartup();
            break;
        case STATE_MST_HANDSHAKE:
            MstHandshake();
            break;
        case STATE_MST_STATUS_CHECK:
            MstStatusCheck();
            break;
        case STATE_FANS_POWERUP:
            FansPowerup();
            break;
        case STATE_HV_CONNECT:
            HvConnect();
            break;
        case STATE_OPEN_DISCHARGE_RELAY:
            OpenDischargeRelay();
            break;
        case STATE_MOTOR_PRECHARGE:
            MotorPrecharge();
            break;
        case STATE_MPPT_PRECHARGE:
            MpptPrecharge();
            break;
        case STATE_CLOSE_LLIM:
            CloseLlim();
            break;
        case STATE_CLOSE_HLIM:
            CloseHlim();
            break;
        case STATE_LV_POWERUP:
            LvPowerup();
            break;
        case STATE_MONITORING:
            Monitoring();
            break;
        case STATE_FAULT:
        default:
            Fault();
            break;
    }
}

// ==== States ====
// One function per FsmState, in state order.
// FSM_Run() calls the current state's function every pass.
// Each state's doc lists its exit conditions and the state each one goes to.
// Every state change restarts g_ticks.state_timeout and g_ticks.state_delay, so the next state's
// timers start from zero.

/**
 * @brief Checks the fault inputs already active at power-up, then puts every output in its safe
 *        starting position.
 *
 * Runs once, on the first pass.
 * First arms the SUPP_ACTIVE interrupt (supp_irq_armed): the supp battery should power the LV side
 * until HvConnect() closes POS.
 * Then CheckStartupFaultPins() runs, before any output is set, and reads this pass's pins, after
 * TESTS_BenchFakeInputs().
 * Then opens all contactors, sets DISCHARGE_TOGGLE_OFF low (the discharge relay stays closed, see
 * OpenDischargeRelay()), turns fans, MPPT, and DIST off, and sets IMD_CTRL.
 *
 * Exit Condition: no fault flag set (immediately).
 * Exit State: STATE_TEL_STARTUP
 *
 * Exit Condition: a fault flag set, by CheckStartupFaultPins() or before (immediately).
 * Exit State: STATE_FAULT
 */
static void Reset(void) {
    g_shared.supp_irq_armed = true; // Before CheckStartupFaultPins(), which reads SUPP_ACTIVE
    CheckStartupFaultPins();

    FSM_OpenAllContactors();
    GPIO_Write(DISCHARGE_TOGGLE_OFF_GPIO_Port, DISCHARGE_TOGGLE_OFF_Pin, GPIO_PIN_RESET);
    GPIO_Write(FAN_CTRL_GPIO_Port,             FAN_CTRL_Pin,             GPIO_PIN_RESET);
    GPIO_Write(MPPT_CTRL_GPIO_Port,            MPPT_CTRL_Pin,            GPIO_PIN_RESET);
    GPIO_Write(DIST_CTRL_GPIO_Port,            DIST_CTRL_Pin,            GPIO_PIN_RESET);
    GPIO_Write(IMD_CTRL_GPIO_Port,             IMD_CTRL_Pin,             GPIO_PIN_SET);

    g_ticks.state_timeout = HAL_GetTick();
    g_ticks.state_delay = HAL_GetTick();
    if (FSM_AnyFaultActive()) {
        g_state = STATE_FAULT; // Straight to STATE_FAULT, without a pass in STATE_TEL_STARTUP
    } else {
        g_state = STATE_TEL_STARTUP;
    }
}

/**
 * @brief Powers DIST and waits for telemetry to come up.
 *
 * Waiting for TEL is enough: DIST powers TEL, so a TEL heartbeat means DIST is up too.
 *
 * Exit Condition: TEL heartbeat received.
 * Enables the TEL and DIST heartbeat checks.
 * Exit State: STATE_MST_HANDSHAKE
 *
 * Exit Condition: TEL_STARTUP_TIMEOUT_MS elapsed.
 * Exit State: STATE_FAULT
 */
static void TelStartup(void) {
    static bool dist_powered = false;

    if (!dist_powered) {
        GPIO_Write(DIST_CTRL_GPIO_Port, DIST_CTRL_Pin, GPIO_PIN_SET);
        dist_powered = true;
        PRINT_STEP("DIST on, waiting for TEL heartbeat");
    }

    if (g_shared.tel_heartbeat_received) {
        g_shared.tel_heartbeat_received = false;
        dist_powered = false;
        g_shared.tel_dist_heartbeat_check_enabled = true;
        g_ticks.tel_heartbeat = HAL_GetTick(); // Heartbeat timeouts count from now
        g_ticks.dist_heartbeat = HAL_GetTick();
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_MST_HANDSHAKE;
        return;
    }

    if (FSM_TimerElapsed(TEL_STARTUP_TIMEOUT_MS, &g_ticks.state_timeout)) {
        dist_powered = false;
        g_fault_flags.tel_startup_timeout = true;
        g_state = STATE_FAULT;
        return;
    }
}

/**
 * @brief MST handshake: waits for MST to pull MASTERBOARD_FAULT high, then low.
 *
 * MST holds the line high while it initializes, then pulls it low when it is done.
 * Seeing both proves MST started and finished.
 * Once the line is low, arms the MASTERBOARD_FAULT interrupt (mst_irq_armed) so a later high is
 * treated as a real fault.
 * MstStatusCheck() comes next.
 *
 * Exit Condition: MASTERBOARD_FAULT seen high, then low.
 * Exit State: STATE_MST_STATUS_CHECK
 *
 * Exit Condition: MST_HANDSHAKE_TIMEOUT_MS elapsed.
 * Exit State: STATE_FAULT
 */
static void MstHandshake(void) {
    static bool pin_went_high = false;

    if (!pin_went_high && (g_shared.pins.mst_fault == GPIO_PIN_SET)) {
        pin_went_high = true;
        PRINT_STEP("MASTERBOARD_FAULT high (MST starting)");
    }

    if (pin_went_high && (g_shared.pins.mst_fault == GPIO_PIN_RESET)) {
        g_shared.mst_irq_armed = true;
        PRINT_STEP("MASTERBOARD_FAULT low, MST fault check armed");
        pin_went_high = false;
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_MST_STATUS_CHECK;
        return;
    }

    if (FSM_TimerElapsed(MST_HANDSHAKE_TIMEOUT_MS, &g_ticks.state_timeout)) {
        pin_went_high = false;
        g_fault_flags.mst_handshake_timeout = true;
        g_state = STATE_FAULT;
        return;
    }
}

/**
 * @brief Waits for MST's status message (its CAN heartbeat) to report a healthy pack.
 *
 * Proves MST's CAN works and its cells have no errors, faults, or warnings.
 * Runs after MstHandshake().
 *
 * Exit Condition: MST status reports healthy.
 * Enables the MST heartbeat check.
 * Exit State: STATE_FANS_POWERUP
 *
 * Exit Condition: MST_STATUS_CHECK_TIMEOUT_MS elapsed.
 * Exit State: STATE_FAULT
 */
static void MstStatusCheck(void) {
    if (g_shared.mst_healthy) {
        PRINT_STEP("MST healthy, pack %ld mV", (long)g_shared.mst_pack_voltage_mv);
        g_shared.mst_heartbeat_check_enabled = true;
        g_ticks.mst_heartbeat = HAL_GetTick(); // Heartbeat timeout counts from now
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_FANS_POWERUP;
        return;
    }

    if (FSM_TimerElapsed(MST_STATUS_CHECK_TIMEOUT_MS, &g_ticks.state_timeout)) {
        g_fault_flags.mst_status_check_timeout = true;
        g_state = STATE_FAULT;
        return;
    }
}

/**
 * @brief Turns on the pack fans before the HV sequence.
 *
 * Runs the fans at full speed for FANS_FULL_SPEED_DURATION_MS, then drops them to half speed.
 *
 * Exit Condition: FANS_FULL_SPEED_DURATION_MS elapsed.
 * Exit State: STATE_HV_CONNECT
 */
static void FansPowerup(void) {
    static bool full_speed_started = false;

    if (!full_speed_started) {
        GPIO_Write(FAN_CTRL_GPIO_Port, FAN_CTRL_Pin, GPIO_PIN_SET);
        __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_3, FANS_FULL_SPEED);
        full_speed_started = true;
        PRINT_STEP("fans at full speed");
    }

    if (FSM_TimerElapsed(FANS_FULL_SPEED_DURATION_MS, &g_ticks.state_delay)) {
        __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_3, FANS_HALF_SPEED);
        PRINT_STEP("fans at half speed");
        full_speed_started = false;
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_HV_CONNECT;
        return;
    }
}

/**
 * @brief Closes the NEG then POS contactors, waiting CONTACTOR_SETTLE_MS before and after each.
 *
 * Once POS closes, the power-path prioritizer switches the LV supply from the supp battery to the
 * DCDC.
 * DCDC_ACTIVE and SUPP_ACTIVE are active-low: low = in use.
 * Just before closing POS, disarms the SUPP_ACTIVE interrupt (supp_irq_armed) and clears the
 * supp_dropout warning: SUPP_ACTIVE going high is the normal swap from here on.
 * On exit, arms the DCDC_ACTIVE interrupt (dcdc_irq_armed), then sets the dcdc_dropout warning from
 * this pass's DCDC_ACTIVE level, since a DCDC that never took over makes no edge.
 * A DCDC that is not in use is only a warning: the HVC carries on either way.
 *
 * Exit Condition: POS closed at least CONTACTOR_SETTLE_MS ago.
 * Exit State: STATE_OPEN_DISCHARGE_RELAY
 */
static void HvConnect(void) {
    static bool neg_closed = false;
    static bool pos_closed = false;

    // Each wait restarts g_ticks.state_delay when it ends, so the next wait starts from there
    if (!neg_closed && FSM_TimerElapsed(CONTACTOR_SETTLE_MS, &g_ticks.state_delay)) {
        GPIO_Write(NEG_CTRL_GPIO_Port, NEG_CTRL_Pin, CONTACTOR_CLOSE);
        neg_closed = true;
        PRINT_STEP("NEG closed");
    }

    if (neg_closed && !pos_closed && FSM_TimerElapsed(CONTACTOR_SETTLE_MS, &g_ticks.state_delay)) {
        // Disarm first, so the interrupt cannot set the warning again after it is cleared
        g_shared.supp_irq_armed = false;
        g_warning_flags.supp_dropout = false;
        GPIO_Write(POS_CTRL_GPIO_Port, POS_CTRL_Pin, CONTACTOR_CLOSE);
        pos_closed = true;
        PRINT_STEP("POS closed, supp dropout check off");
    }

    if (pos_closed && FSM_TimerElapsed(CONTACTOR_SETTLE_MS, &g_ticks.state_delay)) {
        // Arm first, so an edge after this pass's pin read is still caught by the interrupt
        g_shared.dcdc_irq_armed = true;
        FSM_DcdcDropoutCallback(g_shared.pins.dcdc_active, g_shared.dcdc_irq_armed);
        PRINT_STEP("DCDC dropout check armed");
        neg_closed = false;
        pos_closed = false;
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_OPEN_DISCHARGE_RELAY;
        return;
    }
}

/**
 * @brief Opens the discharge relay once the motor side reads discharged.
 *
 * The discharge relay is latching: it stays where it was last put, and it is closed mechanically
 * when the car turns on or off, which discharges the motor side.
 * A DISCHARGE_RELAY_PULSE_MS pulse on DISCHARGE_TOGGLE_OFF opens it, so the pack can charge the
 * motor side in STATE_MOTOR_PRECHARGE.
 * The pin then goes back low, so the relay coil is not left powered.
 *
 * Waits for the motor-side voltage (g_shared.adc.motor_precharge_mv) to be below
 * DISCHARGE_COMPLETE_MV before the pulse.
 * Once started, the pulse always finishes.
 *
 * Exit Condition: pulse finished.
 * Exit State: STATE_MOTOR_PRECHARGE
 *
 * Exit Condition: OPEN_DISCHARGE_RELAY_TIMEOUT_MS elapsed before the motor side read discharged.
 * Exit State: STATE_FAULT
 */
static void OpenDischargeRelay(void) {
    static bool pulse_started = false;

    if (!pulse_started &&
        ((int64_t)g_shared.adc.motor_precharge_mv < DISCHARGE_COMPLETE_MV)) {
        GPIO_Write(DISCHARGE_TOGGLE_OFF_GPIO_Port, DISCHARGE_TOGGLE_OFF_Pin, GPIO_PIN_SET);
        pulse_started = true;
        g_ticks.state_delay = HAL_GetTick();
        PRINT_STEP("motor side %ld mV, pulsing discharge relay open",
                   (long)g_shared.adc.motor_precharge_mv);
    }

    if (pulse_started && FSM_TimerElapsed(DISCHARGE_RELAY_PULSE_MS, &g_ticks.state_delay)) {
        GPIO_Write(DISCHARGE_TOGGLE_OFF_GPIO_Port, DISCHARGE_TOGGLE_OFF_Pin, GPIO_PIN_RESET);
        PRINT_STEP("discharge relay open");
        pulse_started = false;
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_MOTOR_PRECHARGE;
        return;
    }

    if (!pulse_started &&
        FSM_TimerElapsed(OPEN_DISCHARGE_RELAY_TIMEOUT_MS, &g_ticks.state_timeout)) {
        g_fault_flags.open_discharge_relay_timeout = true;
        g_state = STATE_FAULT;
        return;
    }
}

/**
 * @brief Closes the motor precharge contactor and waits for the motor side to charge.
 *
 * Exit Condition: motor precharge voltage >= PRECHARGE_PCT_OF_PACK % of the MST pack voltage,
 *                 and at least MOTOR_PRECHARGE_MIN_MS elapsed.
 * Exit State: STATE_MPPT_PRECHARGE
 *
 * Exit Condition: MOTOR_PRECHARGE_TIMEOUT_MS elapsed.
 * Exit State: STATE_FAULT
 */
static void MotorPrecharge(void) {
    static bool precharge_started = false;

    if (!precharge_started) {
        GPIO_Write(MOTOR_PC_CTRL_GPIO_Port, MOTOR_PC_CTRL_Pin, CONTACTOR_CLOSE);
        precharge_started = true;
        PRINT_STEP("motor precharge started (target %ld mV)",
                   (long)((int64_t)g_shared.mst_pack_voltage_mv * PRECHARGE_PCT_OF_PACK / 100));
    }

    // FSM_TimerElapsed() last, so it only runs once the voltage is reached (see FSM_TimerElapsed())
    if (((int64_t)g_shared.adc.motor_precharge_mv >=
         (int64_t)g_shared.mst_pack_voltage_mv * PRECHARGE_PCT_OF_PACK / 100) &&
        FSM_TimerElapsed(MOTOR_PRECHARGE_MIN_MS, &g_ticks.state_delay)) {
        PRINT_STEP("motor precharge done (%ld mV)", (long)g_shared.adc.motor_precharge_mv);
        precharge_started = false;
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_MPPT_PRECHARGE;
        return;
    }

    if (FSM_TimerElapsed(MOTOR_PRECHARGE_TIMEOUT_MS, &g_ticks.state_timeout)) {
        precharge_started = false;
        g_fault_flags.motor_precharge_timeout = true;
        g_state = STATE_FAULT;
        return;
    }
}

/**
 * @brief Closes the MPPT precharge contactor and waits for the MPPT side to charge.
 *
 * Exit Condition: MPPT precharge voltage >= PRECHARGE_PCT_OF_PACK % of the MST pack voltage,
 *                 and at least MPPT_PRECHARGE_MIN_MS elapsed.
 * Exit State: STATE_CLOSE_LLIM
 *
 * Exit Condition: MPPT_PRECHARGE_TIMEOUT_MS elapsed.
 * Exit State: STATE_FAULT
 */
static void MpptPrecharge(void) {
    static bool precharge_started = false;

    if (!precharge_started) {
        GPIO_Write(MPPT_PC_CTRL_GPIO_Port, MPPT_PC_CTRL_Pin, CONTACTOR_CLOSE);
        precharge_started = true;
        PRINT_STEP("MPPT precharge started (target %ld mV)",
                   (long)((int64_t)g_shared.mst_pack_voltage_mv * PRECHARGE_PCT_OF_PACK / 100));
    }

    // FSM_TimerElapsed() last, so it only runs once the voltage is reached (see FSM_TimerElapsed())
    if (((int64_t)g_shared.adc.mppt_precharge_mv >=
         (int64_t)g_shared.mst_pack_voltage_mv * PRECHARGE_PCT_OF_PACK / 100) &&
        FSM_TimerElapsed(MPPT_PRECHARGE_MIN_MS, &g_ticks.state_delay)) {
        PRINT_STEP("MPPT precharge done (%ld mV)", (long)g_shared.adc.mppt_precharge_mv);
        precharge_started = false;
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_CLOSE_LLIM;
        return;
    }

    if (FSM_TimerElapsed(MPPT_PRECHARGE_TIMEOUT_MS, &g_ticks.state_timeout)) {
        precharge_started = false;
        g_fault_flags.mppt_precharge_timeout = true;
        g_state = STATE_FAULT;
        return;
    }
}

/**
 * @brief Closes the LLIM contactor, then opens the motor precharge contactor.
 *
 * Exit Condition: CONTACTOR_SETTLE_MS elapsed after closing LLIM.
 * Exit State: STATE_CLOSE_HLIM
 */
static void CloseLlim(void) {
    GPIO_Write(LLIM_CTRL_GPIO_Port, LLIM_CTRL_Pin, CONTACTOR_CLOSE);

    if (FSM_TimerElapsed(CONTACTOR_SETTLE_MS, &g_ticks.state_delay)) {
        GPIO_Write(MOTOR_PC_CTRL_GPIO_Port, MOTOR_PC_CTRL_Pin, CONTACTOR_OPEN);
        PRINT_STEP("LLIM closed, motor precharge open");
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_CLOSE_HLIM;
    }
}

/**
 * @brief Closes the HLIM contactor, then opens the MPPT precharge contactor and turns MPPT on.
 *
 * Exit Condition: CONTACTOR_SETTLE_MS elapsed after closing HLIM.
 * Exit State: STATE_LV_POWERUP
 */
static void CloseHlim(void) {
    GPIO_Write(HLIM_CTRL_GPIO_Port, HLIM_CTRL_Pin, CONTACTOR_CLOSE);

    if (FSM_TimerElapsed(CONTACTOR_SETTLE_MS, &g_ticks.state_delay)) {
        GPIO_Write(MPPT_PC_CTRL_GPIO_Port, MPPT_PC_CTRL_Pin, CONTACTOR_OPEN);
        GPIO_Write(MPPT_CTRL_GPIO_Port,    MPPT_CTRL_Pin,    GPIO_PIN_SET);
        PRINT_STEP("HLIM closed, MPPT precharge open, MPPT on");
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_LV_POWERUP;
    }
}

/**
 * @brief Asks the rest of the LV systems to power up, now that the HV path is closed.
 *
 * Sends the LV power-up request every LV_POWERUP_RETRY_MS until it is acknowledged.
 * DIST answers with LV_POWERUP_ACK_ID once the boards it powers are on.
 *
 * Exit Condition: LV_POWERUP_ACK_ID received.
 * Exit State: STATE_MONITORING
 *
 * Exit Condition: LV_POWERUP_TIMEOUT_MS elapsed.
 * Exit State: STATE_FAULT
 */
static void LvPowerup(void) {
    if (FSM_TimerElapsed(LV_POWERUP_RETRY_MS, &g_ticks.lv_powerup_retry)) {
        CAN_Messages_SendLvPowerupRequest();
    }

    if (g_shared.lv_powerup_received) {
        g_shared.lv_powerup_received = false;
        PRINT_STEP("LV power-up ack received");
        g_ticks.state_timeout = HAL_GetTick();
        g_ticks.state_delay = HAL_GetTick();
        g_state = STATE_MONITORING;
        return;
    }

    if (FSM_TimerElapsed(LV_POWERUP_TIMEOUT_MS, &g_ticks.state_timeout)) {
        g_fault_flags.lv_powerup_timeout = true;
        g_state = STATE_FAULT;
        return;
    }
}

/**
 * @brief Normal driving state. Stays here until a fault.
 *
 * With CHARGE_BATTERY, answers each charger status message with a charger control message, so the
 * charger only outputs while it is connected and the HVC is in this state.
 *
 * Faults (ESTOP, IMD, MST, DIST, current, DCDC temperature, heartbeats) are caught by FSM_Run().
 * A DCDC dropout here is only a warning (FSM_DcdcDropoutCallback()): the HVC stays in this state.
 *
 * Exit Condition: any fault flag set (FSM_Run()).
 * Exit State: STATE_FAULT
 */
static void Monitoring(void) {
#if CHARGE_BATTERY
    // Only send the charger control message while the charger is connected (status msg received)
    if (g_shared.charger_status_received) {
        g_shared.charger_status_received = false;
        DEBUG_Output_ChargerStatus(g_shared.charger_status_data);
        CAN_Messages_SendChargerControl();
    }
#endif // CHARGE_BATTERY
}

/**
 * @brief Safe state. Opens all contactors, turns MPPT off, keeps DIST powered, blinks FAULT_LED.
 *
 * DIST stays powered so TEL stays on and can report the fault.
 * The fans are left on to keep cooling.
 * Has no exit; the HVC stays here until it is reset.
 *
 * Side effects: disarms the DCDC_ACTIVE interrupt (dcdc_irq_armed) and clears the dcdc_dropout
 * warning.
 */
static void Fault(void) {
    g_shared.dcdc_irq_armed = false; // Opening the contactors drops the DCDC: not a DCDC dropout
    g_warning_flags.dcdc_dropout = false; // After disarming, so the interrupt cannot set it again
    FSM_OpenAllContactors();
    // Discharge relay coil off, in case STATE_FAULT came mid-pulse (see OpenDischargeRelay())
    GPIO_Write(DISCHARGE_TOGGLE_OFF_GPIO_Port, DISCHARGE_TOGGLE_OFF_Pin, GPIO_PIN_RESET);
    GPIO_Write(MPPT_CTRL_GPIO_Port, MPPT_CTRL_Pin, GPIO_PIN_RESET);
    GPIO_Write(DIST_CTRL_GPIO_Port, DIST_CTRL_Pin, GPIO_PIN_SET);

    if (FSM_TimerElapsed(FAULT_LED_BLINK_MS, &g_ticks.fault_led)) {
        GPIO_Toggle(FAULT_LED_GPIO_Port, FAULT_LED_Pin);
    }
}

// ==== Interrupt callbacks ====
// Called from the fault pin interrupts (HAL_GPIO_EXTI_Callback() in gpio_driver.c) when a fault
// input goes high, in fault flag order.
// Each one only sets its fault flag (FSM_EstopCallback() also turns on ESTOP_LED): FSM_Run() sees
// the flag and goes to STATE_FAULT on the next pass.
// Nothing prints here: the fault is printed from the main loop (debug_output.c).
// FSM_DcdcDropoutCallback() and FSM_SuppDropoutCallback() are the exception: they are called on
// both edges with the pin's level, and set or clear a warning to match it.
// A warning never changes the state, so the FSM keeps running.
// FSM_MstFaultCallback() and the two dropout callbacks do nothing until the FSM arms them.

/**
 * @brief Handles ESTOP going high: turns on ESTOP_LED and sets the estop fault.
 *
 * Called from the GPIO interrupt, and from CheckStartupFaultPins() if already high at startup.
 *
 * Side effects: sets g_fault_flags.estop.
 */
void FSM_EstopCallback(void) {
    GPIO_Write(ESTOP_LED_GPIO_Port, ESTOP_LED_Pin, GPIO_PIN_SET);
    g_fault_flags.estop = true;
}

/**
 * @brief Handles the IMD fault input going high: sets the IMD fault.
 *
 * Called from the GPIO interrupt, and from CheckStartupFaultPins() if already high at startup.
 *
 * Side effects: sets g_fault_flags.imd_fault.
 */
void FSM_ImdFaultCallback(void) {
    g_fault_flags.imd_fault = true;
}

/**
 * @brief Handles MASTERBOARD_FAULT going high: sets the MST fault if it is armed.
 *
 * MST also pulls this line high during the startup handshake, so the GPIO interrupt passes
 * g_shared.mst_irq_armed, which only becomes true in MstHandshake().
 *
 * Side effects: sets g_fault_flags.mst_fault.
 *
 * @param armed true to record the fault, false to ignore this edge.
 */
void FSM_MstFaultCallback(bool armed) {
    if (armed) {
        g_fault_flags.mst_fault = true;
    }
}

/**
 * @brief Handles the shunt monitor alert going high: sets the overcurrent or the reverse current
 *        fault, never both.
 *
 * The alert means the pack current crossed one of the shunt monitor's limits, but not which one.
 * Which one is only in the shunt monitor's alert register (DIAG_ALRT), and reading it would release
 * the latched alert pin, so nothing reads it.
 * The direction of the last shunt reading (g_shared.shunt.current_ma) picks the fault: negative is
 * reverse current, zero or positive is overcurrent.
 * That reading is from just before the alert, so the pick is wrong if the current changed direction
 * since then (within about SHUNT_READ_INTERVAL_MS).
 * Does nothing once either fault is set.
 * Called from the GPIO interrupt, and from CheckStartupFaultPins() if already high at startup.
 *
 * Side effects: may set g_fault_flags.overcurrent or g_fault_flags.reverse_current.
 */
void FSM_HvCurrentAlertCallback(void) {
    if (g_fault_flags.overcurrent || g_fault_flags.reverse_current) {
        return; // Already reported: only one of the two is ever set
    }

    if (g_shared.shunt.current_ma < 0) {
        g_fault_flags.reverse_current = true;
    } else {
        g_fault_flags.overcurrent = true;
    }
}

/**
 * @brief Follows DCDC_ACTIVE: the DCDC dropout warning is on while it is high and off while it is
 *        low, if the check is armed.
 *
 * DCDC_ACTIVE high while the pack is connected means the DCDC is not supplying the LV side (it
 * never took over, or it dropped out and the supply swapped back to the supp battery).
 * Low again means the DCDC took over again.
 * That is a warning, not a fault: the contactors stay closed and the HVC keeps running on supp.
 * DCDC_ACTIVE is active-low and is high until POS closes, so the check is only armed
 * (g_shared.dcdc_irq_armed) from the end of HvConnect() until Fault().
 * Called from the GPIO interrupt on both edges, and once from HvConnect() when it arms the check.
 *
 * Side effects: sets or clears g_warning_flags.dcdc_dropout.
 *
 * @param level DCDC_ACTIVE's level: GPIO_PIN_SET (high) or GPIO_PIN_RESET (low).
 * @param armed true to follow the pin, false to ignore it.
 */
void FSM_DcdcDropoutCallback(GPIO_PinState level, bool armed) {
    if (armed) {
        g_warning_flags.dcdc_dropout = (level == GPIO_PIN_SET); // High = DCDC not in use
    }
}

/**
 * @brief Follows SUPP_ACTIVE: the supp dropout warning is on while it is high and off while it is
 *        low, if the check is armed.
 *
 * SUPP_ACTIVE high before the contactors close means the supp battery is not supplying the LV side.
 * Low again means the supp battery is in use again.
 * That is a warning, not a fault: startup carries on.
 * SUPP_ACTIVE is active-low and goes high on purpose once POS closes and the DCDC takes over, so
 * the check is only armed (g_shared.supp_irq_armed) from Reset() until HvConnect() closes POS.
 * Called from the GPIO interrupt on both edges, and once from CheckStartupFaultPins().
 *
 * Side effects: sets or clears g_warning_flags.supp_dropout.
 *
 * @param level SUPP_ACTIVE's level: GPIO_PIN_SET (high) or GPIO_PIN_RESET (low).
 * @param armed true to follow the pin, false to ignore it.
 */
void FSM_SuppDropoutCallback(GPIO_PinState level, bool armed) {
    if (armed) {
        g_warning_flags.supp_dropout = (level == GPIO_PIN_SET); // High = supp not in use
    }
}

// ==== Helpers ====
// Small functions used by the states and FSM_Run().
// Grouped by topic: general ones first (Timing, Faults), then in hvc_defs.h order (Heartbeats,
// HV current shunt, Supplemental battery, Status LEDs, Contactors).
// Debug output helpers are in debug_output.c.

// --- Timing ---

/**
 * @brief Checks whether interval_ms have passed since *last_tick, and if so restarts the timer.
 *
 * In a condition with other checks, put it last: it restarts the timer when it returns true, so it
 * must only run once the other checks are already true.
 *
 * @param interval_ms Time to wait, in ms.
 * @param last_tick   Timestamp (HAL_GetTick()) the interval is measured from.
 *                    Set to now when it returns true.
 * @return true if the interval has elapsed.
 */
bool FSM_TimerElapsed(uint32_t interval_ms, uint32_t *last_tick) {
    if (HAL_GetTick() - *last_tick >= interval_ms) {
        *last_tick = HAL_GetTick();
        return true;
    }
    return false;
}

// --- Faults ---

/**
 * @brief Checks whether any fault flag is set.
 *
 * Reads g_fault_flags as an array of bools, so new flags are checked automatically.
 *
 * @return true if at least one fault flag is set.
 */
bool FSM_AnyFaultActive(void) {
    const volatile bool *flag = (const volatile bool*)&g_fault_flags;

    for (uint32_t i = 0U; i < sizeof(g_fault_flags); i++) {
        if (flag[i]) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Sets the fault, or the warning, for each input that is already in its fault level at
 *        startup.
 *
 * Fault inputs only interrupt on a change, so one that is already high at power-up never fires.
 * Reads this pass's g_shared.pins.
 * MASTERBOARD_FAULT is skipped: MST holds it high during the startup handshake.
 * DCDC_ACTIVE is skipped: it is high until HvConnect().
 * SUPP_ACTIVE (active-low) should be low: the supp battery powers the HVC until HvConnect().
 * If it is high, that sets the supp_dropout warning, not a fault, and startup carries on; the
 * warning clears if SUPP_ACTIVE goes low later (FSM_SuppDropoutCallback()).
 * HV_CURRENT_ALERT high means the shunt monitor's alert is still latched from before this start
 * (the STM restarted, but the shunt monitor kept its power): the shunt reading is about 0 by now,
 * so it is reported as overcurrent, whichever limit was crossed.
 * Called once from Reset().
 *
 * Side effects: may set g_fault_flags.estop, imd_fault, overcurrent, or reverse_current, and
 * g_warning_flags.supp_dropout.
 */
static void CheckStartupFaultPins(void) {
    // TODO: IMD will get a startup handshake like MST.
    // Then skip it here, and arm its interrupt like mst_irq_armed.
    if (g_shared.pins.estop == GPIO_PIN_SET) {
        FSM_EstopCallback();
    }
    if (g_shared.pins.imd_fault == GPIO_PIN_SET) {
        FSM_ImdFaultCallback();
    }
    if (g_shared.pins.hv_current_alert == GPIO_PIN_SET) {
        FSM_HvCurrentAlertCallback();
    }
    // A warning, not a fault: startup carries on
    FSM_SuppDropoutCallback(g_shared.pins.supp_active, g_shared.supp_irq_armed);
}

// --- Heartbeats ---

/**
 * @brief Sets a heartbeat timeout fault for each checked board whose heartbeat is late, and
 *        mst_unhealthy if the MST heartbeat reports a problem.
 *
 * Each board's heartbeat timer (g_ticks) starts when its check is enabled: TEL and DIST in
 * STATE_TEL_STARTUP, MST in STATE_MST_STATUS_CHECK.
 * Each heartbeat received restarts the timer (its _received flag, set by the CAN receive
 * interrupt).
 * A heartbeat is late when HEARTBEAT_TIMEOUT_MS passes with none received.
 * STATE_MST_STATUS_CHECK only exits on a healthy MST, so after it, a heartbeat reporting a problem
 * is a fault.
 *
 * Side effects: clears the checked boards' _heartbeat_received flags, restarts their g_ticks
 * heartbeat timers, and may set g_fault_flags.tel_heartbeat_timeout, dist_heartbeat_timeout,
 * mst_heartbeat_timeout, or mst_unhealthy.
 */
static void CheckHeartbeats(void) {
    if (g_shared.tel_dist_heartbeat_check_enabled) {
        // A heartbeat received since the last pass restarts its timer
        if (g_shared.tel_heartbeat_received) {
            g_shared.tel_heartbeat_received = false;
            g_ticks.tel_heartbeat = HAL_GetTick();
        }
        if (g_shared.dist_heartbeat_received) {
            g_shared.dist_heartbeat_received = false;
            g_ticks.dist_heartbeat = HAL_GetTick();
        }

        if (FSM_TimerElapsed(HEARTBEAT_TIMEOUT_MS, &g_ticks.tel_heartbeat)) {
            g_fault_flags.tel_heartbeat_timeout = true;
        }
        if (FSM_TimerElapsed(HEARTBEAT_TIMEOUT_MS, &g_ticks.dist_heartbeat)) {
            g_fault_flags.dist_heartbeat_timeout = true;
        }
    }

    if (g_shared.mst_heartbeat_check_enabled) {
        // A heartbeat received since the last pass restarts its timer
        if (g_shared.mst_heartbeat_received) {
            g_shared.mst_heartbeat_received = false;
            g_ticks.mst_heartbeat = HAL_GetTick();
        }

        if (FSM_TimerElapsed(HEARTBEAT_TIMEOUT_MS, &g_ticks.mst_heartbeat)) {
            g_fault_flags.mst_heartbeat_timeout = true;
        }
    }

    if (g_shared.mst_heartbeat_check_enabled && !g_shared.mst_healthy) {
        g_fault_flags.mst_unhealthy = true;
    }
}

// --- HV current shunt ---

/**
 * @brief Sets the overcurrent or the reverse current fault from this pass's shunt reading, never
 *        both.
 *
 * The STM's own check, as a backup to the shunt monitor's alert pin
 * (FSM_HvCurrentAlertCallback()): a reading past SHUNT_CHECK_OVERCURRENT_MA or
 * SHUNT_CHECK_REVERSE_CURRENT_MA (hvc_defs.h) sets that fault, even if the alert never reaches the
 * STM.
 * Does nothing once either fault is set.
 * Called by FSM_Run() every pass.
 *
 * Side effects: may set g_fault_flags.overcurrent or g_fault_flags.reverse_current.
 */
static void CheckShuntCurrent(void) {
    if (g_fault_flags.overcurrent || g_fault_flags.reverse_current) {
        return; // Already reported: only one of the two is ever set
    }

    // The alert interrupt picks from this same reading, so if it fires during this check it sets
    // the same fault as here, never the other one
    int32_t current_ma = g_shared.shunt.current_ma;

    if (current_ma > SHUNT_CHECK_OVERCURRENT_MA) {
        g_fault_flags.overcurrent = true;
    } else if (current_ma < SHUNT_CHECK_REVERSE_CURRENT_MA) {
        g_fault_flags.reverse_current = true;
    }
}

/**
 * @brief Sets the shunt_stale warning and the shunt_read_timeout fault from how long ago the last
 *        good shunt monitor read was.
 *
 * Without good reads, the current stays at its last value, so neither CheckShuntCurrent() nor the
 * alert direction can be trusted.
 * Works like CheckHeartbeats(): each good read (g_shared.shunt.new_read) restarts both timers and
 * clears the warning.
 * No good read for SHUNT_STALE_WARNING_MS sets the warning; it stays set until a good read.
 * No good read for SHUNT_READ_TIMEOUT_MS sets the fault; IGNORE_HV_CURRENT_STM_CHECK turns the
 * fault off (SHUNT_CHECK_READ_TIMEOUT_MS), but not the warning.
 * Checked in every state. Called by FSM_Run() every pass.
 *
 * Side effects: sets or clears g_warning_flags.shunt_stale; may set
 * g_fault_flags.shunt_read_timeout; restarts g_ticks.shunt_stale and g_ticks.shunt_read_timeout.
 */
static void CheckShuntReads(void) {
    // A good read this pass restarts both timers
    if (g_shared.shunt.new_read) {
        g_ticks.shunt_stale = HAL_GetTick();
        g_ticks.shunt_read_timeout = HAL_GetTick();
        g_warning_flags.shunt_stale = false;
    }

    if (FSM_TimerElapsed(SHUNT_STALE_WARNING_MS, &g_ticks.shunt_stale)) {
        g_warning_flags.shunt_stale = true;
    }
    if (FSM_TimerElapsed(SHUNT_CHECK_READ_TIMEOUT_MS, &g_ticks.shunt_read_timeout)) {
        g_fault_flags.shunt_read_timeout = true;
    }
}

// --- DCDC ---

/**
 * @brief Sets the DCDC over-temperature fault from this pass's thermistor reading.
 *
 * A reading above DCDC_TEMP_CHECK_MAX_MC (hvc_defs.h) sets the fault.
 * Checked in every state: before the DCDC runs, the reading is about room temperature.
 * Called by FSM_Run() every pass.
 *
 * Side effects: may set g_fault_flags.dcdc_overtemp.
 */
static void CheckDcdcTemp(void) {
    if (g_shared.adc.dcdc_temp_mc > DCDC_TEMP_CHECK_MAX_MC) {
        g_fault_flags.dcdc_overtemp = true;
    }
}

// --- Supplemental battery ---

/**
 * @brief Turns SUPP_LOW_LED on when the supplemental battery is below SUPP_LOW_THRESHOLD_MV.
 */
static void CheckSuppVoltage(void) {
    uint32_t supp_mv = (uint32_t)g_shared.adc.supp_mv;

    GPIO_PinState state = (supp_mv < SUPP_LOW_THRESHOLD_MV) ? GPIO_PIN_SET : GPIO_PIN_RESET;
    GPIO_Write(SUPP_LOW_LED_GPIO_Port, SUPP_LOW_LED_Pin, state);
}

// --- Status LEDs ---

/**
 * @brief Blinks DEBUG_LED, to show the FSM is running.
 *
 * Toggles every DEBUG_LED_STARTUP_BLINK_MS until the FSM first reaches STATE_MONITORING, then every
 * DEBUG_LED_RUNNING_BLINK_MS.
 * STATE_FAULT does not change the rate: it stays what it was before the fault.
 * Called by FSM_Run() every pass, so a DEBUG_LED that stops blinking means the main loop is stuck.
 */
static void BlinkDebugLed(void) {
    static bool startup_done = false; // Set once the FSM has reached STATE_MONITORING

    if (g_state == STATE_MONITORING) {
        startup_done = true;
    }

    uint32_t blink_ms = startup_done ? DEBUG_LED_RUNNING_BLINK_MS : DEBUG_LED_STARTUP_BLINK_MS;

    if (FSM_TimerElapsed(blink_ms, &g_ticks.debug_led)) {
        GPIO_Toggle(DEBUG_LED_GPIO_Port, DEBUG_LED_Pin);
    }
}

// --- Contactors ---

/**
 * @brief Opens every contactor: NEG, POS, LLIM, HLIM, motor precharge, and MPPT precharge.
 *
 * Used by Reset(), Fault(), and HVC_SafeStop() (hvc_main.c).
 */
void FSM_OpenAllContactors(void) {
    GPIO_Write(NEG_CTRL_GPIO_Port,      NEG_CTRL_Pin,      CONTACTOR_OPEN);
    GPIO_Write(POS_CTRL_GPIO_Port,      POS_CTRL_Pin,      CONTACTOR_OPEN);
    GPIO_Write(LLIM_CTRL_GPIO_Port,     LLIM_CTRL_Pin,     CONTACTOR_OPEN);
    GPIO_Write(HLIM_CTRL_GPIO_Port,     HLIM_CTRL_Pin,     CONTACTOR_OPEN);
    GPIO_Write(MOTOR_PC_CTRL_GPIO_Port, MOTOR_PC_CTRL_Pin, CONTACTOR_OPEN);
    GPIO_Write(MPPT_PC_CTRL_GPIO_Port,  MPPT_PC_CTRL_Pin,  CONTACTOR_OPEN);
}
