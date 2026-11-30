#include "balancing.h"
#include "logging.h"

#include "module_data.h"
#include "mst_defs.h"
#include "mst_main.h"
#include "mst_types.h"
#include "spi_driver.h"


/**
 * @brief Cell input (1 to SLAVE_NUM_CELL_INPUTS) that entry [reg_idx][offset] of volt_mappings
 *      reads. Group A holds C1-C3, group B C4-C6, and so on.
 */
static int CellInput_(int reg_idx, int offset)
{
    return (reg_idx * SLAVE_NUM_MODULES_PER_VOLT_REG) + offset + 1;
}

/**
 * @brief Sets or clears the discharge bit DCCk for cell input k, in one ADBMS1818's copy of its
 *      configuration registers. WriteConfigRegisters() sends it to the chip.
 *
 * DCC bits in the configuration registers (ADBMS1818 datasheet, CFGRA/CFGRB):
 *   DCC1-8:   CFGRA byte 4, bits 0-7
 *   DCC9-12:  CFGRA byte 5, bits 0-3 (bits 4-7 are DCTO, the discharge timer)
 *   DCC13-16: CFGRB byte 0, bits 4-7 (bits 0-3 are GPIO6-9)
 *   DCC17-18: CFGRB byte 1, bits 0-1 (bits 2-7 are DCC0, DTMEN, PS, FDRF, MUTE)
 * Only the one DCC bit is changed.
 *
 * @param slave The ADBMS1818 to change.
 * @param cell Cell input, 1 to SLAVE_NUM_CELL_INPUTS.
 * @param discharge true to discharge the cell on that input.
 */
static void SetDischargeBit_(slave_t *slave, int cell, bool discharge)
{
    int reg_num;
    int byte_idx;
    int bit;

    if (cell < 1 || cell > SLAVE_NUM_CELL_INPUTS) {
        LOG_ERROR("Cell input %d is out of range!", cell);
        ERROR_HANDLER_LOGGED();
        return;
    }

    if (cell <= 8) {
        reg_num = 0;
        byte_idx = 4;
        bit = cell - 1;
    } else if (cell <= 12) {
        reg_num = 0;
        byte_idx = 5;
        bit = cell - 9;
    } else if (cell <= 16) {
        reg_num = 1;
        byte_idx = 0;
        bit = (cell - 13) + 4;
    } else {
        reg_num = 1;
        byte_idx = 1;
        bit = cell - 17;
    }

    uint8_t mask = (uint8_t)(1U << bit);
    if (discharge) {
        slave->config_regs[reg_num][byte_idx] |= mask;
    } else {
        slave->config_regs[reg_num][byte_idx] &= (uint8_t)(~mask);
    }
}

/**
 * @brief Decides whether one module should be discharged, from its voltage above the pack minimum
 *      and the pack's faults and warnings.
 */
static bool ShouldBalanceModule_(const pack_state_t *pack_state, const module_t *module)
{
    // Absolute difference in mV of this module's voltage vs the minimum voltage in the pack
    if (module->voltage_mv < pack_state->min_voltage_mV) {
        ERROR_HANDLER_LOGGED();
    }
    uint32_t voltage_diff_mv = module->voltage_mv - pack_state->min_voltage_mV;

    bool voltage_in_balancing_range = MIN_BALANCE_VOLT_DIFF_MV <= voltage_diff_mv && voltage_diff_mv <= MAX_BALANCE_VOLT_DIFF_MV;
    bool is_safe_to_balance = !(pack_faults.raw) && !(pack_warnings.bits.warn_low_voltage) && !(pack_warnings.bits.warn_high_temperature);

    return pack_state->balancing_enable && voltage_in_balancing_range && is_safe_to_balance;
}

void DoBalancing(pack_state_t *pack_state, module_t pack_modules[NUM_MODULES], slave_t slaves[SLAVE_NUM_DEVICES]) {
    // clear status before accumulating balancing status of each module below
    pack_state->balancing_active = false;

    // Every cell input of every ADBMS: a module is discharged on the input its voltage is read
    // from, and inputs with no module (-1) are always set to not discharge.
    for (int dev_num = 0; dev_num < SLAVE_NUM_DEVICES; dev_num++) {
        for (int reg_idx = 0; reg_idx < SLAVE_NUM_VOLT_REG; reg_idx++) {
            for (int offset = 0; offset < SLAVE_NUM_MODULES_PER_VOLT_REG; offset++) {
                int module_idx = slaves[dev_num].volt_mappings[reg_idx][offset];
                bool if_balance = false;

                if (module_idx >= 0 && module_idx < NUM_MODULES) {
                    if_balance = ShouldBalanceModule_(pack_state, &pack_modules[module_idx]);
                    pack_modules[module_idx].is_balancing = if_balance;
                    pack_state->balancing_active |= if_balance;
                }

                SetDischargeBit_(&slaves[dev_num], CellInput_(reg_idx, offset), if_balance);
            }
        }
    }

    WriteConfigRegisters(slaves);
}

void PauseAllBalancing() {
    Slave_WakeUp();
    Slave_SendCmd(CMD_MUTE);
}

void ResumeAllBalancing() {
    Slave_WakeUp();
    Slave_SendCmd(CMD_UNMUTE);
}

#if (INT_TEST_SLAVE == RUN || INT_TEST_SLAVE_BAL_VOLT == RUN)
void Debug_SetBalancingForModules(slave_t slaves[SLAVE_NUM_DEVICES], bool module_enables[NUM_MODULES]) {

    for (int slave_num = 0; slave_num < SLAVE_NUM_DEVICES; slave_num++) {
        for (int reg_idx = 0; reg_idx < SLAVE_NUM_VOLT_REG; reg_idx++) {
            for (int offset = 0; offset < SLAVE_NUM_MODULES_PER_VOLT_REG; offset++) {
                int module_idx = slaves[slave_num].volt_mappings[reg_idx][offset];
                bool if_balance = false;

                if (module_idx >= 0 && module_idx < NUM_MODULES) {
                    if_balance = module_enables[module_idx];
                    pack_modules[module_idx].is_balancing = if_balance;
                    pack_state.balancing_active |= if_balance;
                }

                SetDischargeBit_(&slaves[slave_num], CellInput_(reg_idx, offset), if_balance);
            }
        }
    }

    WriteConfigRegisters(slaves);
}
#endif // (INT_TEST_SLAVE == RUN || INT_TEST_SLAVE_BAL_VOLT == RUN)
