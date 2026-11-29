#include "gpio_driver.h"
#include "stm32f1xx_hal_gpio.h"
#include "uart_driver.h"
#include "main.h"
#include "fsm.h"

/**
 * @brief Read the current logic state of a GPIO pin.
 * @param port GPIO port instance (for example, DIST_CTRL_GPIO_Port).
 * @param pin GPIO pin mask (for example, DIST_CTRL_Pin).
 * @return GPIO pin state as GPIO_PIN_SET or GPIO_PIN_RESET.
 */
GPIO_PinState GPIO_Read(GPIO_TypeDef *port, uint16_t pin) {
    return HAL_GPIO_ReadPin(port, pin);
}

/**
 * @brief Write a logic state to a GPIO pin.
 * @param port GPIO port instance (for example, DIST_CTRL_GPIO_Port).
 * @param pin GPIO pin mask (for example, DIST_CTRL_Pin).
 * @param state Output state to write: GPIO_PIN_SET or GPIO_PIN_RESET.
 */
void GPIO_Write(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state) {
    HAL_GPIO_WritePin(port, pin, state);
}

/**
 * @brief Toggle the output state of a GPIO pin.
 * @param port GPIO port instance (for example, GPIOA, GPIOB).
 * @param pin GPIO pin mask (for example, GPIO_PIN_5).
 */
void GPIO_Toggle(GPIO_TypeDef *port, uint16_t pin) {
    HAL_GPIO_TogglePin(port, pin);
}

/**
 * @brief HAL callback for the fault and warning input interrupts: calls the matching callback in
 *        fsm.c.
 *
 * Each input interrupts on both edges (rising and falling, set in cube gpio.c), so this reads the
 * pin to get its level now.
 * Fault inputs: high means fault, and the callback sets the fault flag.
 * Low does nothing: fault flags are never cleared.
 * Warning inputs (DCDC_ACTIVE, SUPP_ACTIVE): the level is passed on either way, and the callback
 * sets the warning while the pin is high and clears it when the pin is low.
 * A pin interrupt turned off by the bench overrides (TESTS_BenchBlockFakedPinInterrupts(), tests.c)
 * never reaches here.
 *
 * Side effects: may set g_fault_flags.estop, imd_fault, mst_fault, overcurrent, or reverse_current,
 * and may set or clear g_warning_flags.dcdc_dropout or supp_dropout (through the fsm.c callbacks).
 *
 * @param GPIO_Pin Pin that triggered the interrupt (for example, ESTOP_Pin).
 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    switch (GPIO_Pin) {
        case ESTOP_Pin:
            // Emergency stop pressed: turn on ESTOP_LED and set the estop fault
            if (HAL_GPIO_ReadPin(ESTOP_GPIO_Port, ESTOP_Pin) == GPIO_PIN_SET) {
                FSM_EstopCallback();
            }
            break;

        case IMD_GPIO_IN_Pin:
            // IMD reports an insulation fault: set the IMD fault
            if (HAL_GPIO_ReadPin(IMD_GPIO_IN_GPIO_Port, IMD_GPIO_IN_Pin) == GPIO_PIN_SET) {
                FSM_ImdFaultCallback();
            }
            break;

        case MASTERBOARD_FAULT_Pin:
            // Ignored until MstHandshake() arms it: MST holds this pin high during startup
            if (HAL_GPIO_ReadPin(MASTERBOARD_FAULT_GPIO_Port, MASTERBOARD_FAULT_Pin) ==
                GPIO_PIN_SET) {
                FSM_MstFaultCallback(g_shared.mst_irq_armed);
            }
            break;

        case HV_CURRENT_ALERT_Pin:
            // Shunt monitor alert, pack current past a limit: the callback sets the overcurrent or
            // reverse current fault, picked by the direction of the last shunt reading
            if (HAL_GPIO_ReadPin(HV_CURRENT_ALERT_GPIO_Port, HV_CURRENT_ALERT_Pin) ==
                GPIO_PIN_SET) {
                FSM_HvCurrentAlertCallback();
            }
            break;

        case DCDC_ACTIVE_Pin:
            // DCDC not in use (high) or in use again (low): turns the DCDC dropout warning on or
            // off, not a fault.
            // Ignored until HvConnect() arms it: DCDC_ACTIVE (active-low) is high until then
            FSM_DcdcDropoutCallback(HAL_GPIO_ReadPin(DCDC_ACTIVE_GPIO_Port, DCDC_ACTIVE_Pin),
                                    g_shared.dcdc_irq_armed);
            break;

        case SUPP_ACTIVE_Pin:
            // Supp not in use (high) or in use again (low): turns the supp dropout warning on or
            // off, not a fault.
            // Ignored once HvConnect() closes POS: the DCDC takes over then
            FSM_SuppDropoutCallback(HAL_GPIO_ReadPin(SUPP_ACTIVE_GPIO_Port, SUPP_ACTIVE_Pin),
                                    g_shared.supp_irq_armed);
            break;

        default:
            // Not a fault or warning input
            break;
    }
}
