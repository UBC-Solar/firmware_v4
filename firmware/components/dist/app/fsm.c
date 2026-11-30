/**
 * @file fsm.c
 * @brief DIST FSM core: init and run, states, interrupt callbacks, and helpers
 *
 * The FSM turns the LV boards' power on once the HVC asks for it, then watches for faults.
 * In state order, it: waits for the HVC's LV power-up request, turns every eFuse on, then
 * monitors ESTOP, the HVC fault message, and the eFuse FAULT pins.
 * Any fault goes to STATE_FAULT, which turns every eFuse off and stays there until a reset.
 *
 * Sections, in order:
 *   GLOBAL VARIABLES:    the DIST-wide variables (types in dist_types.h).
 *   PUBLIC API:          FSM_Init() and FSM_Run(), called from dist_main.c.
 *   STATES:              one function per FsmState, in state order.
 *   INTERRUPT CALLBACKS: called from the eFuse FAULT pin interrupts.
 *   HELPERS:             small functions used by the states and FSM_Run().
 */

#include "fsm.h"

// HAL and CubeMX
#include "stm32f1xx_hal.h"
#include "main.h" // Pin names

// Drivers
#include "gpio_driver.h"

// Runtime
#include "gpio_runtime.h"
#include "led_runtime.h"

// DIST app
#include "can_messages.h"
#include "debug_output.h"
#include "dist_defs.h"

// States, in state order
static void Startup(void);
static void EnableEfuses(void);
static void Normal(void);
static void Fault(void);

// Fault checks
static void CheckEstop(void);
static void ArmEfuseFaults(void);
static void LatchFaultCauses(void);

// ==== Global variables ====
// The one variable of each DIST-wide type (types in dist_types.h).
// Any file that includes fsm.h can use them.
// g_fault_flags is volatile because the CAN interrupt writes it.
// g_state stays volatile to be safe, but only the main loop writes it.
// g_shared marks its interrupt-written fields volatile.

volatile FsmState   g_state;
volatile FaultFlags g_fault_flags;
SharedData          g_shared;
Ticks               g_ticks;

// ==== Public API ====
// Called from dist_main.c: FSM_Init() once at startup, FSM_Run() every pass.

/**
 * @brief Sets the starting FSM state. Call once from DIST_Init().
 *
 * Side effects: writes g_state and g_ticks.state_entry.
 */
void FSM_Init(void) {
    g_ticks.state_entry = HAL_GetTick();
    g_state = STATE_STARTUP;
}

/**
 * @brief Runs one pass of the FSM. Call from DIST_Main() every pass.
 *
 * In order: prints the debug output (DEBUG_Output_Run(), debug_output.c), checks ESTOP, switches to
 * STATE_FAULT if any fault flag is set, latches the fault's causes on its first pass in
 * STATE_FAULT, sends periodic CAN messages, then runs the current state's function.
 *
 * A fault reaches STATE_FAULT one of two ways.
 * A state that finds a fault sets its flag and goes to STATE_FAULT itself, in the same pass.
 * The CAN interrupt only sets a flag; the FSM_AnyFaultActive() check here then moves to STATE_FAULT
 * on the next pass.
 *
 * Side effects: may set g_fault_flags.estop and change g_state.
 */
void FSM_Run(void) {
    DEBUG_Output_Run(); // First, so it sees this pass's state and flags

    CheckEstop();

    if (FSM_AnyFaultActive()) {
        g_state = STATE_FAULT;
    }

    if (g_state == STATE_FAULT) {
        LatchFaultCauses(); // Before CAN_Messages_SendAll(), so every fault message carries them
    }

    CAN_Messages_SendAll();

    switch (g_state) {
        case STATE_STARTUP:
            Startup();
            break;

        case STATE_ENABLE_EFUSES:
            EnableEfuses();
            break;

        case STATE_NORMAL:
            Normal();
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

/**
 * @brief Waits for the HVC to ask for LV power, with every eFuse still off.
 *
 * Blinks DEBUG_LED every STARTUP_LED_BLINK_MS while waiting.
 * ESTOP and the HVC fault message are checked by FSM_Run(); the eFuse FAULT pins are not armed yet.
 *
 * Exit Condition: LV power-up request received from the HVC.
 * Exit State: STATE_ENABLE_EFUSES
 */
static void Startup(void) {
    if (FSM_TimerElapsed(STARTUP_LED_BLINK_MS, &g_ticks.debug_led)) {
        GPIO_Toggle(DEBUG_GPIO_Port, DEBUG_Pin);
    }

    if (g_shared.lv_powerup_received) {
        PRINT_STEP("LV power-up request received");
        g_ticks.state_entry = HAL_GetTick();
        g_state = STATE_ENABLE_EFUSES;
        return;
    }
}

/**
 * @brief Turns every eFuse on.
 *
 * Runs once, for one pass.
 * The eFuse FAULT interrupts stay unarmed: Normal() arms them once the outputs have settled.
 * Also sends the LV power-up acknowledge straight away, so the HVC does not wait for the periodic
 * one, and turns DEBUG_LED on.
 *
 * Exit Condition: none (immediately).
 * Exit State: STATE_NORMAL
 */
static void EnableEfuses(void) {
    FSM_EnableAllEfuses();

    GPIO_Write(DEBUG_GPIO_Port, DEBUG_Pin, GPIO_PIN_SET);
    CAN_Messages_SendLvPowerupAck();
    PRINT_STEP("eFuses on");

    g_ticks.state_entry = HAL_GetTick();
    g_state = STATE_NORMAL;
}

/**
 * @brief Normal running state: every eFuse is on. Arms the eFuse FAULT check once they settle.
 *
 * For the first EFUSE_SETTLE_MS in this state the eFuse FAULT pins are ignored, so power-up
 * transients do not fault.
 * After that, ArmEfuseFaults() arms the pin interrupts and faults on any FAULT pin already low.
 * From then on a trip sets its fault flag from the interrupt, and FSM_Run() moves to STATE_FAULT.
 * ESTOP and the HVC fault message are checked by FSM_Run().
 *
 * Exit Condition: an eFuse FAULT pin already low when the check is armed.
 * Exit State: STATE_FAULT
 */
static void Normal(void) {
    if ((HAL_GetTick() - g_ticks.state_entry) < EFUSE_SETTLE_MS) {
        return;
    }

    if (!g_shared.efuse_irq_armed) {
        ArmEfuseFaults();

        if (FSM_AnyFaultActive()) {
            g_state = STATE_FAULT;
            return;
        }
    }
}

/**
 * @brief Safe state. Turns every eFuse off and blinks DEBUG_LED and the panel fault LED.
 *
 * The DIST fault CAN message (CAN_Messages_SendAll()) carries the causes FSM_Run() latched on the
 * first pass here (LatchFaultCauses()).
 * Has no exit; the DIST stays here until it is reset.
 */
static void Fault(void) {
    FSM_DisableAllEfuses();

    if (FSM_TimerElapsed(FAULT_LED_BLINK_MS, &g_ticks.debug_led)) {
        GPIO_Toggle(DEBUG_GPIO_Port, DEBUG_Pin);
        LED_Toggle(LED_OUT_DIST_FAULT); // Does nothing if the LED panel was not found
    }
}

// ==== Interrupt callbacks ====
// Called from the eFuse FAULT pin interrupts (HAL_GPIO_EXTI_Callback() in gpio_driver.c) when a
// FAULT pin falls, in fault flag order, and from ArmEfuseFaults() for a pin already low.
// The TPS259631 FAULT pin is open-drain and active-low: it falls when the eFuse shuts its output
// off (overcurrent or overtemperature).
// Each one only sets its fault flag: FSM_Run() sees the flag and goes to STATE_FAULT on the next
// pass.
// Each does nothing until Normal() arms the check (g_shared.efuse_irq_armed), once the eFuses have
// settled.
// Nothing prints here: the fault is printed from the main loop (debug_output.c).

/**
 * @brief Handles DRD_FUSE falling: sets the DRD eFuse fault if it is armed.
 *
 * Side effects: sets g_fault_flags.drd_fuse.
 *
 * @param armed true to record the fault, false to ignore this edge.
 */
void FSM_DrdFuseFaultCallback(bool armed) {
    if (armed) {
        g_fault_flags.drd_fuse = true;
    }
}

/**
 * @brief Handles MDI_FUSE falling: sets the MDI eFuse fault if it is armed.
 *
 * Side effects: sets g_fault_flags.mdi_fuse.
 *
 * @param armed true to record the fault, false to ignore this edge.
 */
void FSM_MdiFuseFaultCallback(bool armed) {
    if (armed) {
        g_fault_flags.mdi_fuse = true;
    }
}

/**
 * @brief Handles SPARE_FUSE falling: sets the SPARE eFuse fault if it is armed.
 *
 * Side effects: sets g_fault_flags.spare_fuse.
 *
 * @param armed true to record the fault, false to ignore this edge.
 */
void FSM_SpareFuseFaultCallback(bool armed) {
    if (armed) {
        g_fault_flags.spare_fuse = true;
    }
}

/**
 * @brief Handles SPARE_CTRL_FUSE falling: sets the SPARE_CTRL eFuse fault if it is armed.
 *
 * Side effects: sets g_fault_flags.spare_ctrl_fuse.
 *
 * @param armed true to record the fault, false to ignore this edge.
 */
void FSM_SpareCtrlFuseFaultCallback(bool armed) {
    if (armed) {
        g_fault_flags.spare_ctrl_fuse = true;
    }
}

// ==== Helpers ====
// Small functions used by the states and FSM_Run().
// Grouped by topic: Timing, Faults, eFuses.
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
 * @brief Sets the ESTOP fault while ESTOP is pressed, unless IGNORE_ESTOP is on.
 *
 * ESTOP is active-low and polled every pass (g_shared.pins), in every state.
 *
 * Side effects: may set g_fault_flags.estop.
 */
static void CheckEstop(void) {
    if (!IGNORE_ESTOP && (g_shared.pins.estop == GPIO_PIN_RESET)) {
        g_fault_flags.estop = true;
    }
}

/**
 * @brief Saves the fault flags as the fault's causes, and disarms the eFuse FAULT check, once.
 *
 * Called by FSM_Run() every pass in STATE_FAULT; only the first call does anything.
 * The DIST fault message sends these causes, not the live flags, so faults that only follow from
 * the DIST faulting don't look like causes: the HVC's fault message sent because the DIST faulted,
 * and eFuse FAULT pins falling as Fault() turns the eFuses off (hence the disarm, first).
 *
 * Side effects: clears g_shared.efuse_irq_armed; sets g_shared.fault_causes and
 * g_shared.fault_causes_latched.
 */
static void LatchFaultCauses(void) {
    if (g_shared.fault_causes_latched) {
        return;
    }

    g_shared.efuse_irq_armed = false;
    g_shared.fault_causes = g_fault_flags;
    g_shared.fault_causes_latched = true;
}

/**
 * @brief Arms the eFuse FAULT interrupts, then sets the fault for each FAULT pin already low.
 *
 * The pins only interrupt on a falling edge, so one that went low before arming never fires.
 * Arms first, then reads the pins fresh (not this pass's g_shared.pins, read before arming), so a
 * pin that falls at any point is caught by the interrupt, the read, or both.
 * Called once from Normal(), once the eFuses have settled.
 *
 * Side effects: sets g_shared.efuse_irq_armed; may set g_fault_flags.drd_fuse, mdi_fuse,
 * spare_fuse, or spare_ctrl_fuse.
 */
static void ArmEfuseFaults(void) {
    PinLevels pins;

    g_shared.efuse_irq_armed = true;
    pins = GPIO_Runtime_Read();

    if (pins.drd_fuse == GPIO_PIN_RESET) {
        FSM_DrdFuseFaultCallback(true);
    }
    if (pins.mdi_fuse == GPIO_PIN_RESET) {
        FSM_MdiFuseFaultCallback(true);
    }
    if (pins.spare_fuse == GPIO_PIN_RESET) {
        FSM_SpareFuseFaultCallback(true);
    }
    if (pins.spare_ctrl_fuse == GPIO_PIN_RESET) {
        FSM_SpareCtrlFuseFaultCallback(true);
    }

    PRINT_STEP("eFuses settled, eFuse fault check armed");
}

// --- eFuses ---
// Each CTRL pin drives the EN pin of a TPS259631 eFuse: high turns its output on, low turns it off.

/**
 * @brief Turns every eFuse output on: SPARE_CTRL, MDI, DRD, and SPARE_MUX.
 *
 * SPARE_MUX stays off with KEEP_SPARE_MUX_OFF (dist_defs.h).
 * Used by EnableEfuses().
 */
void FSM_EnableAllEfuses(void) {
    GPIO_Write(SPARE_CTRL_GPIO_Port, SPARE_CTRL_Pin, GPIO_PIN_SET);
    GPIO_Write(MDI_CTRL_GPIO_Port,   MDI_CTRL_Pin,   GPIO_PIN_SET);
    GPIO_Write(DRD_CTRL_GPIO_Port,   DRD_CTRL_Pin,   GPIO_PIN_SET);
    if (!KEEP_SPARE_MUX_OFF) {
        GPIO_Write(SPARE_MUX_CTRL_GPIO_Port, SPARE_MUX_CTRL_Pin, GPIO_PIN_SET);
    }
}

/**
 * @brief Turns every eFuse output off: SPARE_CTRL, MDI, DRD, and SPARE_MUX.
 *
 * Used by Fault().
 */
void FSM_DisableAllEfuses(void) {
    GPIO_Write(SPARE_CTRL_GPIO_Port,     SPARE_CTRL_Pin,     GPIO_PIN_RESET);
    GPIO_Write(MDI_CTRL_GPIO_Port,       MDI_CTRL_Pin,       GPIO_PIN_RESET);
    GPIO_Write(DRD_CTRL_GPIO_Port,       DRD_CTRL_Pin,       GPIO_PIN_RESET);
    GPIO_Write(SPARE_MUX_CTRL_GPIO_Port, SPARE_MUX_CTRL_Pin, GPIO_PIN_RESET);
}
