/**
 * @file gpio_driver.c
 * @brief GPIO pin access and the eFuse FAULT pin interrupts.
 */

#include "gpio_driver.h"

// HAL and CubeMX
#include "main.h" // Pin names

// DIST app
#include "fsm.h" // eFuse fault callbacks, g_shared.efuse_irq_armed

/**
 * @brief Read the current logic state of a GPIO pin.
 * @param port GPIO port instance (for example, ESTOP_GPIO_GPIO_Port).
 * @param pin GPIO pin mask (for example, ESTOP_GPIO_Pin).
 * @return GPIO pin state as GPIO_PIN_SET or GPIO_PIN_RESET.
 */
GPIO_PinState GPIO_Read(GPIO_TypeDef *port, uint16_t pin) {
    return HAL_GPIO_ReadPin(port, pin);
}

/**
 * @brief Write a logic state to a GPIO pin.
 * @param port GPIO port instance (for example, DRD_CTRL_GPIO_Port).
 * @param pin GPIO pin mask (for example, DRD_CTRL_Pin).
 * @param state Output state to write: GPIO_PIN_SET or GPIO_PIN_RESET.
 */
void GPIO_Write(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state) {
    HAL_GPIO_WritePin(port, pin, state);
}

/**
 * @brief Toggle the output state of a GPIO pin.
 * @param port GPIO port instance (for example, DEBUG_GPIO_Port).
 * @param pin GPIO pin mask (for example, DEBUG_Pin).
 */
void GPIO_Toggle(GPIO_TypeDef *port, uint16_t pin) {
    HAL_GPIO_TogglePin(port, pin);
}

/**
 * @brief Turns the eFuse FAULT pins into falling-edge interrupts. Call once from DIST_Init().
 *
 * The TPS259631 FAULT pin is open-drain and active-low (pulled up on the board), so a falling edge
 * means the eFuse shut its output off.
 * DRD, MDI, SPARE_CTRL and SPARE are on GPIOB (PB12-PB15), which share EXTI15_10_IRQn.
 * SPARE_MUX is on PC6, which uses EXTI9_5_IRQn.
 * Both handlers are in the USER CODE section of cube stm32f1xx_it.c.
 * Edges are ignored until Normal() arms them (g_shared.efuse_irq_armed) once the eFuses settle.
 *
 * TODO: set these pins up as EXTI in dist.ioc instead, so cube gpio.c and stm32f1xx_it.c generate
 * this (as the HVC does).
 */
void GPIO_InitEfuseFaultInterrupts(void) {
    GPIO_InitTypeDef gpio_init = {0};

    gpio_init.Mode = GPIO_MODE_IT_FALLING;
    gpio_init.Pull = GPIO_NOPULL;

    gpio_init.Pin = DRD_FUSE_Pin | MDI_FUSE_Pin | SPARE_CTRL_FUSE_Pin | SPARE_FUSE_Pin;
    HAL_GPIO_Init(DRD_FUSE_GPIO_Port, &gpio_init);

    gpio_init.Pin = SPARE_MUX_FUSE_Pin;
    HAL_GPIO_Init(SPARE_MUX_FUSE_GPIO_Port, &gpio_init);

    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
}

/**
 * @brief HAL callback for the pin interrupts: calls the eFuse fault callback for the pin that fell.
 *
 * Only the eFuse FAULT pins interrupt, on a falling edge (GPIO_InitEfuseFaultInterrupts()), so the
 * pin is not read again here.
 * Each callback in fsm.c sets its fault flag if g_shared.efuse_irq_armed is true.
 *
 * Side effects: may set g_fault_flags.drd_fuse, mdi_fuse, spare_fuse, spare_ctrl_fuse, or
 * spare_mux_fuse (through the fsm.c callbacks).
 *
 * @param GPIO_Pin Pin that triggered the interrupt (for example, DRD_FUSE_Pin).
 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    switch (GPIO_Pin) {
        case DRD_FUSE_Pin:
            FSM_DrdFuseFaultCallback(g_shared.efuse_irq_armed);
            break;

        case MDI_FUSE_Pin:
            FSM_MdiFuseFaultCallback(g_shared.efuse_irq_armed);
            break;

        case SPARE_FUSE_Pin:
            FSM_SpareFuseFaultCallback(g_shared.efuse_irq_armed);
            break;

        case SPARE_CTRL_FUSE_Pin:
            FSM_SpareCtrlFuseFaultCallback(g_shared.efuse_irq_armed);
            break;

        case SPARE_MUX_FUSE_Pin:
            FSM_SpareMuxFuseFaultCallback(g_shared.efuse_irq_armed);
            break;

        default:
            // Not an eFuse FAULT pin
            break;
    }
}
