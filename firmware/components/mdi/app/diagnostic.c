/**
 * @file    diagnostic.c
 * @brief   MDI diagnostic telemetry and fault flag handling.
 */

#include "diagnostic.h"

#include "can_driver.h"
#include "git_version.h"
#include "mdi_driver.h"
#include "gpio_driver.h"
#include "mcu_health_driver.h"
#include "rtd_driver.h"
#include "stm32f1xx_hal_gpio.h"


static MdiDiagnosticFlags s_diagnostic_flags = {0};

static const CAN_TxHeaderTypeDef mdi_time_since_bootup_header = {
	.StdId = MDI_TIME_SINCE_BOOTUP_CAN_ID,
	.ExtId = 0x0000,
	.IDE = CAN_ID_STD,
	.RTR = CAN_RTR_DATA,
	.DLC = 4
};

static const CAN_TxHeaderTypeDef mdi_diagnostic_flags_header = {
	.StdId = MDI_DIAGNOSTIC_FLAGS_CAN_ID,
	.ExtId = 0x0000,
	.IDE = CAN_ID_STD,
	.RTR = CAN_RTR_DATA,
	.DLC = 3
};

static const CAN_TxHeaderTypeDef mdi_motor_temp_header = {
	.StdId = MDI_MOTOR_TEMP_CAN_ID,
	.ExtId = 0x0000,
	.IDE = CAN_ID_STD,
	.RTR = CAN_RTR_DATA,
	.DLC = 6
};

static const CAN_TxHeaderTypeDef mdi_mcu_health_header = {
	.StdId = MDI_MCU_HEALTH_CAN_ID,
	.ExtId = 0x0000,
	.IDE = CAN_ID_STD,
	.RTR = CAN_RTR_DATA,
	.DLC = 4
};

static const CAN_TxHeaderTypeDef mdi_commit_hash_header = {
	.StdId = MDI_COMMIT_HASH_CAN_ID,
	.ExtId = 0x0000,
	.IDE = CAN_ID_STD,
	.RTR = CAN_RTR_DATA,
	.DLC = GIT_VERSION_CAN_DLC
};

/**
 * @brief Sets or clears the motor over-temperature diagnostic bit.
 * @param is_motor_over_temp true to set the flag, false to clear it.
 */
static void DiagnosticSetMotorOverTemp(bool is_motor_over_temp);

void DiagnosticInit(void)
{
	s_diagnostic_flags.raw = 0U;
}

void DiagnosticSetIwdgCrash(bool has_crash)
{
	s_diagnostic_flags.bits.mdi_crash_iwdg = has_crash;
}

void DiagnosticSetVoltageOverThreshold(bool is_over_threshold)
{
	s_diagnostic_flags.bits.mdi_voltage_over_threshold = is_over_threshold;
}

static void DiagnosticSetMotorOverTemp(bool is_motor_over_temp)
{
	s_diagnostic_flags.bits.mdi_motor_over_temp = is_motor_over_temp;
}

void DiagnosticSendTimeSinceBootup(void)
{
	static uint32_t time_since_bootup_counter = 0;
	uint8_t data[4];

	data[0] = (uint8_t)(time_since_bootup_counter & 0xFFU);
	data[1] = (uint8_t)((time_since_bootup_counter >> 8) & 0xFFU);
	data[2] = (uint8_t)((time_since_bootup_counter >> 16) & 0xFFU);
	data[3] = (uint8_t)((time_since_bootup_counter >> 24) & 0xFFU);

	GpioDriverToggleDebugLed();
	CanDriverSend(&mdi_time_since_bootup_header, data);
	time_since_bootup_counter++;
}

void DiagnosticSendCommitHash(void)
{
	uint8_t data[GIT_VERSION_CAN_DLC];

	GitVersionPackCan(data);
	CanDriverSend(&mdi_commit_hash_header, data);
}

void DiagnosticSendRtdTemp(void)
{
	static int32_t s_last_rtd_temp_c = 0;
	int32_t rtd_temp_c = 0;
	RtdStatus rtd_status = RtdDriverGetTemp(&rtd_temp_c);
	RtdFaultFlags faults = RtdDriverGetFaults();
	bool rtd_read_success = (rtd_status == RtdStatusOk);

	GpioDriverToggleRtdFaultLed(faults);

	s_diagnostic_flags.bits.mdi_rtd_fault = (faults != 0U);
	s_diagnostic_flags.bits.mdi_rtd_comm_error = (rtd_status == RtdStatusHalError);

	if (rtd_read_success)
	{
		s_last_rtd_temp_c = rtd_temp_c;
		if (!s_diagnostic_flags.bits.mdi_motor_over_temp && rtd_temp_c >= MOTOR_OVER_TEMP_SET_C)
		{
			DiagnosticSetMotorOverTemp(true);
		}
		else if (s_diagnostic_flags.bits.mdi_motor_over_temp && rtd_temp_c <= (MOTOR_OVER_TEMP_SET_C - 5)) // cancels out noise
		{
			DiagnosticSetMotorOverTemp(false);
		}
	}
	else
	{
		rtd_temp_c = s_last_rtd_temp_c;
	}

	uint8_t data[8];
	data[0] = (uint8_t)(rtd_read_success);
	data[1] = (uint8_t)(rtd_temp_c & 0xFFU);
	data[2] = (uint8_t)((rtd_temp_c >> 8) & 0xFFU);
	data[3] = (uint8_t)((rtd_temp_c >> 16) & 0xFFU);
	data[4] = (uint8_t)((rtd_temp_c >> 24) & 0xFFU);
	data[5] = (uint8_t)faults;

	CanDriverSend(&mdi_motor_temp_header, data);
}

void DiagnosticSendMcuHealth(void)
{
	uint16_t vdd_mv = 0;
	int16_t temp_c = 0;
	bool mcu_read_success = (McuHealthDriverReadVddMv(&vdd_mv) == HAL_OK) &&
	                        (McuHealthDriverReadTempC(vdd_mv, &temp_c) == HAL_OK);

	s_diagnostic_flags.bits.mdi_mcu_adc_read_fail = !mcu_read_success;

	if (mcu_read_success)
	{
		s_diagnostic_flags.bits.mdi_mcu_under_voltage = (vdd_mv < MCU_UNDER_VOLTAGE_MV);

		if (!s_diagnostic_flags.bits.mdi_mcu_over_temp && temp_c >= MCU_OVER_TEMP_SET_C)
		{
			s_diagnostic_flags.bits.mdi_mcu_over_temp = true;
		}
		else if (s_diagnostic_flags.bits.mdi_mcu_over_temp && temp_c <= (MCU_OVER_TEMP_SET_C - 5)) // cancels out noise
		{
			s_diagnostic_flags.bits.mdi_mcu_over_temp = false;
		}
	}
	else
	{
		vdd_mv = 0;
		temp_c = 0;
	}

	uint8_t data[4];
	data[0] = (uint8_t)(vdd_mv & 0xFFU);
	data[1] = (uint8_t)((vdd_mv >> 8) & 0xFFU);
	data[2] = (uint8_t)((uint16_t)temp_c & 0xFFU);
	data[3] = (uint8_t)(((uint16_t)temp_c >> 8) & 0xFFU);

	CanDriverSend(&mdi_mcu_health_header, data);
}

void DiagnosticSendFlags(void)
{
	uint8_t data[3];
	s_diagnostic_flags.bits.mdi_dac_i2c_error = MdiTakeDacI2cError();
	data[0] = s_diagnostic_flags.raw;
	data[1] = CanDriverGetTec();
	data[2] = CanDriverGetRec();

	CanDriverSend(&mdi_diagnostic_flags_header, data);
}
