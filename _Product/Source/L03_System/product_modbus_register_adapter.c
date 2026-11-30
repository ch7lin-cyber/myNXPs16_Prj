/*
 * Copyright 2026
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "product_modbus_register_adapter.h"
#include "product_temperature_input_types.h"
#include "ProductConfig.h"
#include "ProductDacConfig.h"

#include "EventService.h"
#include "FactoryCalibrationService.h"
#include "product_factory_calibration_storage.h"
#include "FaultService.h"
#include "SafetyService.h"
#include "SystemFaultService.h"
#include "SnapshotService.h"
#include "SystemEventService.h"
#include "WarningService.h"
#include "ModbusRegisterAdapter.h"
#include "PwmOutputService.h"
#include "DigitalInputService.h"
#include "DigitalOutputService.h"
#include "bsp_analog_output.h"
#include "product_fram_bank_test.h"
#include "product_dip_switch_driver.h"
#include "product_adc_driver.h"
#include "product_sensor_configuration_consumer.h"
#include "product_rotary_switch_driver.h"
#include "product_temperature_range_resolver.h"

#include <stddef.h>
#include <string.h>

#define PRODUCT_TEMPERATURE_VALUE_MIN              (-99999.0F)
#define PRODUCT_TEMPERATURE_VALUE_MAX              (99999.0F)
#define PRODUCT_FILTER_TIME_CONSTANT_MIN_SECONDS   (0.0F)
#define PRODUCT_FILTER_TIME_CONSTANT_MAX_SECONDS   (60.0F)

#define PRODUCT_INPUT_ERROR_NONE                   (61U)

typedef struct _product_modbus_register_context
{
    product_temperature_input_monitor_t
        monitor[PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT];
    product_temperature_input_config_t
        activeConfig[PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT];
    product_temperature_input_config_t
        pendingConfig[PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT];
    uint16_t
        configurationRevision[PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT];
    uint16_t diagnosticFaultIndex;
    uint16_t diagnosticResetResult;
    uint16_t diagnosticResetLastCode;
    uint32_t diagnosticResetTimestampMs;
    uint32_t systemTimestampMs;
    uint16_t systemEventIndex;
    uint16_t snapshotIndex;
    bool pendingDirty[PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT];
    product_pwm_output_config_t
        activePwmConfig[PRODUCT_MODBUS_PWM_CHANNEL_COUNT];
    product_pwm_output_config_t
        pendingPwmConfig[PRODUCT_MODBUS_PWM_CHANNEL_COUNT];
    uint16_t pwmConfigurationRevision;
    uint16_t pwmPendingMask;
    uint16_t activeDacCode[PRODUCT_MODBUS_DAC_CHANNEL_COUNT];
    uint16_t pendingDacCode[PRODUCT_MODBUS_DAC_CHANNEL_COUNT];
    uint16_t dacConfigurationRevision;
    uint16_t dacPendingMask;
    uint16_t dacStatus;
    uint16_t dacFailedChannel;
    uint16_t pendingDigitalOutputMask;
    uint16_t digitalOutputPendingMask;
    product_low_voltage_monitor_t lowVoltageMonitor;
    uint16_t dtxReserved[PRODUCT_MODBUS_DTX_REGISTER_COUNT];
    uint16_t dtxDiMask;
    bool dtxDiWritten;
} product_modbus_register_context_t;

static product_modbus_register_context_t s_registerContext =
{
    .monitor =
    {
        {0.0F, PRODUCT_INPUT_ERROR_NONE, 0.0F},
        {0.0F, PRODUCT_INPUT_ERROR_NONE, 0.0F},
        {0.0F, PRODUCT_INPUT_ERROR_NONE, 0.0F},
        {0.0F, PRODUCT_INPUT_ERROR_NONE, 0.0F}
    },
    .activeConfig =
    {
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0},
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0},
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0},
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0}
    },
    .pendingConfig =
    {
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0},
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0},
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0},
        {0.5F, PRODUCT_SENSOR_TYPE_TC_K, EVENT_CJC_SOURCE_INTERNAL_TMP20, 0}
    },
    .activePwmConfig =
    {
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE},
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE},
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE},
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE}
    },
    .pendingPwmConfig =
    {
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE},
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE},
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE},
        {PWM_OUTPUT_PERIOD_DEFAULT_MS, 0U,
         PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE}
    },
    .pwmConfigurationRevision = 0U,
    .pwmPendingMask = 0U,
    .activeDacCode = {0U, 0U, 0U, 0U},
    .pendingDacCode = {0U, 0U, 0U, 0U},
    .dacConfigurationRevision = 0U,
    .dacPendingMask = 0U,
    .dacStatus = PRODUCT_MODBUS_DAC_STATUS_READY,
    .dacFailedChannel = PRODUCT_MODBUS_DAC_FAILED_CHANNEL_NONE,
    .pendingDigitalOutputMask = 0U,
    .digitalOutputPendingMask = 0U,
    .diagnosticResetResult = PRODUCT_DIAGNOSTICS_RESET_RESULT_READY,
    .lowVoltageMonitor =
    {
        0U, 0U, PRODUCT_MODBUS_LOW_VOLTAGE_STATUS_NOT_INITIALIZED,
        false, false, false
    }
};

static void FloatToRegisters(float value, uint16_t *highWord, uint16_t *lowWord)
{
    uint32_t bits;

    (void)memcpy(&bits, &value, sizeof(bits));
    *highWord = (uint16_t)(bits >> 16U);
    *lowWord = (uint16_t)(bits & 0xFFFFU);
}

static float RegistersToFloat(uint16_t highWord, uint16_t lowWord)
{
    uint32_t bits = ((uint32_t)highWord << 16U) | (uint32_t)lowWord;
    float value;

    (void)memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool IsTemperatureValueValid(float value)
{
    /* NaN fails both ordered comparisons; infinities exceed the limits. */
    return (value >= PRODUCT_TEMPERATURE_VALUE_MIN) &&
           (value <= PRODUCT_TEMPERATURE_VALUE_MAX);
}

static bool IsFilterTimeConstantValid(float value)
{
    /* Keep this freestanding: do not introduce a libm __isfinitef symbol. */
    return (value >= PRODUCT_FILTER_TIME_CONSTANT_MIN_SECONDS) &&
           (value <= PRODUCT_FILTER_TIME_CONSTANT_MAX_SECONDS);
}

static bool IsSensorTypeValid(uint16_t value)
{
    return (value == PRODUCT_SENSOR_TYPE_OFF) ||
           (value == PRODUCT_SENSOR_TYPE_TC_B) ||
           (value == PRODUCT_SENSOR_TYPE_TC_C) ||
           (value == PRODUCT_SENSOR_TYPE_TC_D) ||
           (value == PRODUCT_SENSOR_TYPE_TC_E) ||
           (value == PRODUCT_SENSOR_TYPE_TC_J) ||
           (value == PRODUCT_SENSOR_TYPE_TC_K) ||
           (value == PRODUCT_SENSOR_TYPE_TC_N) ||
           (value == PRODUCT_SENSOR_TYPE_TC_R) ||
           (value == PRODUCT_SENSOR_TYPE_TC_S) ||
           (value == PRODUCT_SENSOR_TYPE_TC_T) ||
           (value == PRODUCT_SENSOR_TYPE_TC_L) ||
           (value == PRODUCT_SENSOR_TYPE_TC_U) ||
           (value == PRODUCT_SENSOR_TYPE_TC_TXK) ||
           (value == PRODUCT_SENSOR_TYPE_RTD_100_OHM) ||
           (value == PRODUCT_SENSOR_TYPE_RTD_1000_OHM) ||
           (value == PRODUCT_SENSOR_TYPE_RTD_JPT100) ||
           (value == PRODUCT_SENSOR_TYPE_RTD_NI120) ||
           (value == PRODUCT_SENSOR_TYPE_RTD_CU50) ||
           (value == PRODUCT_SENSOR_TYPE_VOLTAGE_0_5V) ||
           (value == PRODUCT_SENSOR_TYPE_VOLTAGE_0_10V) ||
           (value == PRODUCT_SENSOR_TYPE_VOLTAGE_0_50MV) ||
           (value == PRODUCT_SENSOR_TYPE_CURRENT_0_20MA) ||
           (value == PRODUCT_SENSOR_TYPE_CURRENT_4_20MA);
}

static bool ResolveTemperatureRegisterRange(
    uint16_t startingAddress,
    uint16_t quantity,
    uint8_t *channel,
    uint16_t *offset)
{
    uint16_t relative;
    uint16_t localOffset;
    uint8_t input;

    if ((quantity == 0U) ||
        (startingAddress < PRODUCT_MODBUS_TEMPERATURE_INPUT_BASE_ADDRESS) ||
        (startingAddress > PRODUCT_MODBUS_TEMPERATURE_INPUT_LAST_ADDRESS))
    {
        return false;
    }
    relative = (uint16_t)(startingAddress -
                          PRODUCT_MODBUS_TEMPERATURE_INPUT_BASE_ADDRESS);
    input = (uint8_t)(relative /
                      PRODUCT_MODBUS_TEMPERATURE_INPUT_INSTANCE_STRIDE);
    localOffset = (uint16_t)(relative %
                             PRODUCT_MODBUS_TEMPERATURE_INPUT_INSTANCE_STRIDE);
    if ((input >= PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) ||
        (localOffset > 10U) ||
        (((uint32_t)localOffset + quantity) > 11UL))
    {
        return false;
    }
    if (channel != NULL)
    {
        *channel = input;
    }
    if (offset != NULL)
    {
        *offset = localOffset;
    }
    return true;
}

static bool IsPwmRangeValid(uint16_t startingAddress, uint16_t quantity)
{
    uint32_t endingAddress;

    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + (uint32_t)quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_PWM_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_PWM_LAST_ADDRESS);
}

static bool IsDacRangeValid(uint16_t startingAddress, uint16_t quantity)
{
    uint32_t endingAddress;

    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + (uint32_t)quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_DAC_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_DAC_LAST_ADDRESS);
}

static bool IsDigitalInputRangeValid(uint16_t startingAddress,
                                     uint16_t quantity)
{
    uint32_t endingAddress;

    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + (uint32_t)quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_DI_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_DI_LAST_ADDRESS);
}

static bool IsDigitalOutputRangeValid(uint16_t startingAddress,
                                      uint16_t quantity)
{
    uint32_t endingAddress;

    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + (uint32_t)quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_DO_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_DO_LAST_ADDRESS);
}

static bool IsDipSwitchRangeValid(uint16_t startingAddress,
                                  uint16_t quantity)
{
    uint32_t endingAddress;

    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + (uint32_t)quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_DIP_SWITCH_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_DIP_SWITCH_LAST_ADDRESS);
}

static bool IsLowVoltageRangeValid(uint16_t startingAddress,
                                   uint16_t quantity)
{
    uint32_t endingAddress;

    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + (uint32_t)quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_LOW_VOLTAGE_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_LOW_VOLTAGE_LAST_ADDRESS);
}

static bool IsRotarySwitchRangeValid(uint16_t startingAddress,
                                     uint16_t quantity)
{
    uint32_t endingAddress;

    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + (uint32_t)quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_ROTARY_SWITCH_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_ROTARY_SWITCH_LAST_ADDRESS);
}

static bool IsPwmConfigValueValid(uint16_t field, uint16_t value)
{
    if (field == PRODUCT_MODBUS_PWM_PERIOD_OFFSET)
    {
        return (value >= PWM_OUTPUT_PERIOD_MIN_MS) &&
               (value <= PWM_OUTPUT_PERIOD_MAX_MS);
    }
    if (field == PRODUCT_MODBUS_PWM_DUTY_OFFSET)
    {
        return value <= HAL_PWM_DUTY_MAX_PERMILLE;
    }
    if (field == PRODUCT_MODBUS_PWM_UPDATE_MODE_OFFSET)
    {
        return (value == PRODUCT_MODBUS_PWM_UPDATE_IMMEDIATE) ||
               (value == PRODUCT_MODBUS_PWM_UPDATE_NEXT_CYCLE);
    }
    return false;
}

static bool IsCommonSerialLineField(ModbusSerialRegisterOffset_t field)
{
    return ((field == MODBUS_SERIAL_REGISTER_BAUD_CODE) ||
            (field == MODBUS_SERIAL_REGISTER_DATA_BITS) ||
            (field == MODBUS_SERIAL_REGISTER_PARITY) ||
            (field == MODBUS_SERIAL_REGISTER_STOP_BITS) ||
            (field == MODBUS_SERIAL_REGISTER_PROTOCOL));
}

static ModbusExceptionCode_t WriteProductSerialRegister(
    uint16_t address,
    uint16_t value)
{
    ModbusSerialRegisterInfo_t information;
    uint16_t peer_address;
    ModbusExceptionCode_t result;

    if (!ModbusRegisterAdapter_ResolveSerialAddress(address, &information))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }
    if ((information.field == MODBUS_SERIAL_REGISTER_ROLE) ||
        ((information.port == 1U) &&
         (information.field == MODBUS_SERIAL_REGISTER_UNIT_ID)) ||
        (information.access == MODBUS_REGISTER_ACCESS_READ_ONLY))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }

    if ((information.field == MODBUS_SERIAL_REGISTER_PROTOCOL) &&
        (value != (uint16_t)SERIAL_PROTOCOL_MODBUS_RTU) &&
        (value != (uint16_t)SERIAL_PROTOCOL_MODBUS_ASCII))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }

    if (information.field == MODBUS_SERIAL_REGISTER_APPLY)
    {
        result = ModbusRegisterAdapter_WriteSingleRegister(
            NULL, 0x1208U, value);
        if (result != MODBUS_EXCEPTION_NONE)
        {
            return result;
        }
        return ModbusRegisterAdapter_WriteSingleRegister(
            NULL, 0x1218U, value);
    }

    result = ModbusRegisterAdapter_WriteSingleRegister(
        NULL, address, value);
    if ((result != MODBUS_EXCEPTION_NONE) ||
        !IsCommonSerialLineField(information.field))
    {
        return result;
    }

    if (!ModbusRegisterAdapter_GetSerialAddress(
            (information.port == 0U) ? 1U : 0U,
            information.field,
            &peer_address))
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }
    return ModbusRegisterAdapter_WriteSingleRegister(
        NULL, peer_address, value);
}

static bool IsFactoryCalibrationRangeValid(uint16_t startingAddress,
                                           uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_FACTORY_CAL_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_FACTORY_CAL_LAST_ADDRESS);
}

static bool IsVersionRangeValid(uint16_t startingAddress, uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_VERSION_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_VERSION_LAST_USED_ADDRESS);
}

static bool IsFactoryFramRangeValid(uint16_t startingAddress,
                                    uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_FACTORY_FRAM_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_FACTORY_FRAM_LAST_ADDRESS);
}

static bool IsDiagnosticsRangeValid(uint16_t startingAddress,
                                    uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_DIAGNOSTICS_BASE_ADDRESS) &&
           (endingAddress <=
            PRODUCT_MODBUS_DIAGNOSTICS_LAST_USED_ADDRESS);
}

static bool IsAdcDiagnosticsRangeValid(uint16_t startingAddress,
                                       uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >=
            PRODUCT_MODBUS_ADC_DIAGNOSTICS_BASE_ADDRESS) &&
           (endingAddress <=
            PRODUCT_MODBUS_ADC_DIAGNOSTICS_LAST_ADDRESS);
}

static bool IsSystemStatusRangeValid(uint16_t startingAddress,
                                     uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_SYSTEM_STATUS_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_SYSTEM_STATUS_LAST_ADDRESS);
}

static bool IsSystemEventRangeValid(uint16_t startingAddress,
                                    uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_SYSTEM_EVENT_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_SYSTEM_EVENT_LAST_ADDRESS);
}

static bool IsSnapshotRangeValid(uint16_t startingAddress,
                                 uint16_t quantity)
{
    uint32_t endingAddress;
    if (quantity == 0U)
    {
        return false;
    }
    endingAddress = (uint32_t)startingAddress + quantity - 1UL;
    return (startingAddress >= PRODUCT_MODBUS_SNAPSHOT_BASE_ADDRESS) &&
           (endingAddress <= PRODUCT_MODBUS_SNAPSHOT_LAST_ADDRESS);
}

static void Uint32ToRegisters(uint32_t value, uint16_t *high, uint16_t *low)
{
    *high = (uint16_t)(value >> 16U);
    *low = (uint16_t)value;
}

static void Int32ToRegisters(int32_t value, uint16_t *high, uint16_t *low)
{
    uint32_t bits = (uint32_t)value;
    *high = (uint16_t)(bits >> 16U);
    *low = (uint16_t)bits;
}

/* Permanent calibration data map, independent of ADC debug tracing. */
static ModbusExceptionCode_t ReadFactoryCalibrationData(
    uint16_t address, uint16_t quantity, uint16_t *values)
{
    uint16_t index;
    for (index = 0U; index < quantity; index++)
    {
        uint16_t relative = (uint16_t)(address + index -
            PRODUCT_MODBUS_FACTORY_CAL_DATA_BASE_ADDRESS);
        uint8_t channel = (uint8_t)(relative /
            PRODUCT_MODBUS_FACTORY_CAL_DATA_CHANNEL_STRIDE);
        uint16_t channel_offset = (uint16_t)(relative %
            PRODUCT_MODBUS_FACTORY_CAL_DATA_CHANNEL_STRIDE);
        uint8_t profile = (uint8_t)(channel_offset /
            PRODUCT_MODBUS_FACTORY_CAL_DATA_PROFILE_STRIDE);
        uint16_t offset = (uint16_t)(channel_offset %
            PRODUCT_MODBUS_FACTORY_CAL_DATA_PROFILE_STRIDE);
        HalAdcFactoryCalibration_t calibration;
        uint16_t high, low;
        values[index] = 0U;
        if (profile >= PRODUCT_MODBUS_FACTORY_CAL_DATA_PROFILE_COUNT)
        {
            continue; /* Reserved tail of each channel. */
        }
        if (!FactoryCalibrationService_GetCalibration(channel,
                (FactoryCalibrationProfile_t)profile, &calibration))
        {
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
        switch (offset)
        {
            case 0U:
            case 1U:
                Int32ToRegisters(calibration.measured_zero_uv, &high, &low);
                values[index] = (offset == 0U) ? high : low;
                break;
            case 2U:
            case 3U:
                Int32ToRegisters(calibration.measured_span_uv, &high, &low);
                values[index] = (offset == 2U) ? high : low;
                break;
            case 4U:
                values[index] = calibration.valid ? 1U : 0U;
                break;
            case 5U:
                values[index] = FactoryCalibrationService_IsCalibrated(
                    channel, (FactoryCalibrationProfile_t)profile) ? 1U : 0U;
                break;
            default:
                break;
        }
    }
    return MODBUS_EXCEPTION_NONE;
}

static void BuildFactoryCalibrationImage(uint16_t *registers)
{
    FactoryCalibrationSnapshot_t snapshot;
    (void)memset(registers, 0, 14U * sizeof(registers[0]));
    FactoryCalibrationService_GetSnapshot(&snapshot);
    registers[3] = snapshot.input;
    registers[4] = (uint16_t)snapshot.profile;
    registers[5] = (uint16_t)snapshot.state;
    registers[6] = (uint16_t)snapshot.error;
    Int32ToRegisters(snapshot.live_uv, &registers[7], &registers[8]);
    Int32ToRegisters(snapshot.pending_zero_uv,
                     &registers[9], &registers[10]);
    Int32ToRegisters(snapshot.pending_span_uv,
                     &registers[11], &registers[12]);
    registers[13] = snapshot.revision;
}

static void BuildFactoryCalibrationStatusImage(uint16_t *registers)
{
    FactoryCalibrationSnapshot_t snapshot;
    FactoryCalibrationTargets_t targets;
    ProductFactoryCalibrationStorageStatus_t storage;
    memset(registers, 0, 8U * sizeof(registers[0]));
    FactoryCalibrationService_GetSnapshot(&snapshot);
    if (FactoryCalibrationService_GetTargets(snapshot.profile, &targets))
    {
        Int32ToRegisters(targets.zero_uv, &registers[0], &registers[1]);
        Int32ToRegisters(targets.span_uv, &registers[2], &registers[3]);
    }
    ProductFactoryCalibrationStorage_GetStatus(&storage);
    registers[4] = storage.ready ? 1U : 0U;
    registers[5] = storage.loaded_records;
    registers[6] = storage.last_error;
    registers[7] = storage.corrupt_records;
}

static void BuildDiagnosticsImage(
    const product_modbus_register_context_t *registerContext,
    uint16_t *registers)
{
    FaultRecord_t fault;

    (void)memset(registers, 0, 15U * sizeof(registers[0]));
    registers[0] = FaultService_GetActiveCount();
    registers[1] = registerContext->diagnosticFaultIndex;

    if (FaultService_GetActiveByIndex(
            registerContext->diagnosticFaultIndex, &fault))
    {
        registers[2] = (uint16_t)fault.code;
        registers[3] = fault.last_detail;
        registers[4] = fault.last_configuration_revision;
        Uint32ToRegisters(fault.last_event_id,
                          &registers[5], &registers[6]);
        Uint32ToRegisters(fault.occurrence_count,
                          &registers[7], &registers[8]);
    }
    /* Reset Code and Reset Key are write-only and always read as zero. */
    registers[11] = registerContext->diagnosticResetResult;
    registers[12] = registerContext->diagnosticResetLastCode;
    Uint32ToRegisters(registerContext->diagnosticResetTimestampMs,
                      &registers[13], &registers[14]);
}

static void BuildSystemStatusImage(uint16_t *registers)
{
    WarningServiceStatus_t warning;
    SafetyServiceStatus_t safety;
    SystemEventRecord_t event;
    SnapshotRecord_t snapshot;

    (void)memset(registers, 0, 16U * sizeof(registers[0]));
    if (WarningService_GetStatus(&warning))
    {
        Uint32ToRegisters(warning.warning_source_mask,
                          &registers[0], &registers[1]);
    }
    if (SafetyService_GetStatus(&safety))
    {
        Uint32ToRegisters(safety.active_source_mask,
                          &registers[2], &registers[3]);
        Uint32ToRegisters(safety.latched_source_mask,
                          &registers[4], &registers[5]);
        Uint32ToRegisters(safety.trip_source_mask,
                          &registers[6], &registers[7]);
        registers[14] = (uint16_t)safety.state;
        registers[15] = safety.output_inhibited ? 1U : 0U;
    }
    registers[8] = SystemEventService_GetCount();
    registers[9] = SnapshotService_GetCount();
    if (SystemEventService_GetNewest(0U, &event))
    {
        Uint32ToRegisters(event.sequence, &registers[10], &registers[11]);
    }
    if (SnapshotService_GetNewest(0U, &snapshot))
    {
        Uint32ToRegisters(snapshot.sequence,
                          &registers[12], &registers[13]);
    }
}

static void BuildSystemEventImage(
    const product_modbus_register_context_t *registerContext,
    uint16_t *registers)
{
    SystemEventRecord_t event;

    (void)memset(registers, 0, 12U * sizeof(registers[0]));
    registers[0] = registerContext->systemEventIndex;
    if (SystemEventService_GetOldest(
            registerContext->systemEventIndex, &event))
    {
        Uint32ToRegisters(event.sequence, &registers[1], &registers[2]);
        Uint32ToRegisters(event.timestamp_ms,
                          &registers[3], &registers[4]);
        registers[5] = (uint16_t)event.domain;
        registers[6] = (uint16_t)event.state;
        registers[7] = event.code;
        registers[8] = event.detail;
        registers[9] = event.configuration_revision;
        Uint32ToRegisters(event.correlation_event_id,
                          &registers[10], &registers[11]);
    }
}

static void BuildSnapshotImage(
    const product_modbus_register_context_t *registerContext,
    uint16_t *registers)
{
    SnapshotRecord_t snapshot;
    uint16_t value;

    (void)memset(registers, 0, 27U * sizeof(registers[0]));
    registers[0] = registerContext->snapshotIndex;
    if (SnapshotService_GetOldest(registerContext->snapshotIndex, &snapshot))
    {
        Uint32ToRegisters(snapshot.sequence, &registers[1], &registers[2]);
        Uint32ToRegisters(snapshot.timestamp_ms,
                          &registers[3], &registers[4]);
        registers[5] = (uint16_t)snapshot.source;
        registers[6] = snapshot.code;
        registers[7] = snapshot.detail;
        registers[8] = snapshot.configuration_revision;
        Uint32ToRegisters(snapshot.event_id,
                          &registers[9], &registers[10]);
        for (value = 0U; value < SNAPSHOT_SERVICE_VALUE_COUNT; value++)
        {
            Int32ToRegisters(snapshot.values[value],
                             &registers[11U + (value * 2U)],
                             &registers[12U + (value * 2U)]);
        }
    }
}

static uint16_t ReadAdcDiagnosticValue(
    const ProductAdcDriverDiagnostics_t *diagnostics,
    uint16_t offset)
{
    uint16_t high;
    uint16_t low;

    switch (offset)
    {
        case 0U: return diagnostics->initialized ? 1U : 0U;
        case 1U: return diagnostics->device_id;
        case 2U: return diagnostics->last_status_register;
        case 3U: return diagnostics->active_fault_categories;
        case 4U: return diagnostics->last_fault_categories;
        case 5U:
        case 6U:
            Int32ToRegisters(diagnostics->last_driver_status, &high, &low);
            return (offset == 5U) ? high : low;
        case 7U:
        case 8U:
            Uint32ToRegisters(diagnostics->initial_error_register, &high, &low);
            return (offset == 7U) ? high : low;
        case 9U:
        case 10U:
            Uint32ToRegisters(diagnostics->first_error_register, &high, &low);
            return (offset == 9U) ? high : low;
        case 11U:
        case 12U:
            Uint32ToRegisters(diagnostics->last_error_register, &high, &low);
            return (offset == 11U) ? high : low;
        case 13U:
        case 14U:
            Uint32ToRegisters(diagnostics->latched_error_register, &high, &low);
            return (offset == 13U) ? high : low;
        case 15U:
        case 16U:
            Uint32ToRegisters(diagnostics->initialization_attempts, &high, &low);
            return (offset == 15U) ? high : low;
        case 17U:
        case 18U:
            Uint32ToRegisters(diagnostics->successful_samples, &high, &low);
            return (offset == 17U) ? high : low;
        case 19U:
        case 20U:
            Uint32ToRegisters(diagnostics->discarded_samples, &high, &low);
            return (offset == 19U) ? high : low;
        case 21U:
        case 22U:
            Uint32ToRegisters(diagnostics->not_ready_polls, &high, &low);
            return (offset == 21U) ? high : low;
        case 23U:
        case 24U:
            Uint32ToRegisters(diagnostics->error_register_reads, &high, &low);
            return (offset == 23U) ? high : low;
        case 25U:
        case 26U:
            Uint32ToRegisters(
                diagnostics->error_register_read_failures, &high, &low);
            return (offset == 25U) ? high : low;
        case 27U:
        case 28U:
            Uint32ToRegisters(diagnostics->crc_errors, &high, &low);
            return (offset == 27U) ? high : low;
        case 29U:
        case 30U:
            Uint32ToRegisters(diagnostics->transport_errors, &high, &low);
            return (offset == 29U) ? high : low;
        case 31U:
        case 32U:
            Uint32ToRegisters(diagnostics->device_errors, &high, &low);
            return (offset == 31U) ? high : low;
        case 33U:
        case 34U:
            Uint32ToRegisters(diagnostics->communication_faults, &high, &low);
            return (offset == 33U) ? high : low;
        case 35U:
        case 36U:
            Uint32ToRegisters(diagnostics->integrity_faults, &high, &low);
            return (offset == 35U) ? high : low;
        case 37U:
        case 38U:
            Uint32ToRegisters(diagnostics->reference_faults, &high, &low);
            return (offset == 37U) ? high : low;
        case 39U:
        case 40U:
            Uint32ToRegisters(diagnostics->conversion_faults, &high, &low);
            return (offset == 39U) ? high : low;
        case 41U:
        case 42U:
            Uint32ToRegisters(diagnostics->input_voltage_faults, &high, &low);
            return (offset == 41U) ? high : low;
        case 43U:
        case 44U:
            Uint32ToRegisters(diagnostics->internal_faults, &high, &low);
            return (offset == 43U) ? high : low;
        case 45U:
        case 46U:
            Uint32ToRegisters(diagnostics->unexpected_por_faults, &high, &low);
            return (offset == 45U) ? high : low;
        case 47U:
        case 48U:
            Uint32ToRegisters(diagnostics->last_raw_code, &high, &low);
            return (offset == 47U) ? high : low;
        case 49U:
            return diagnostics->last_channel;
        case 50U:
            return (uint16_t)(
                ((uint16_t)diagnostics->consecutive_transaction_errors << 8U) |
                diagnostics->consecutive_clean_samples);
        case 51U:
        case 52U:
            Int32ToRegisters(diagnostics->last_microvolts, &high, &low);
            return (offset == 51U) ? high : low;
#if PRODUCT_ADC_DEBUG_ENABLE
        case 53U:
        case 54U:
            Uint32ToRegisters(diagnostics->configure_attempts, &high, &low);
            return (offset == 53U) ? high : low;
        case 55U:
        case 56U:
            Uint32ToRegisters(diagnostics->configured_io_control1,
                              &high, &low);
            return (offset == 55U) ? high : low;
        case 57U:
        case 58U:
            Uint32ToRegisters(diagnostics->configured_channel0, &high, &low);
            return (offset == 57U) ? high : low;
        case 59U:
        case 60U:
            Uint32ToRegisters(diagnostics->configured_config0, &high, &low);
            return (offset == 59U) ? high : low;
        case 61U:
        case 62U:
            Uint32ToRegisters(diagnostics->configured_filter0, &high, &low);
            return (offset == 61U) ? high : low;
        case 63U:
            return diagnostics->configuration_registers_valid ? 1U : 0U;
#endif
        default:
            return 0U;
    }
}

#if PRODUCT_ADC_DEBUG_ENABLE
static void Int64ToRegisters(int64_t value, uint16_t *registers)
{
    uint64_t bits = (uint64_t)value;
    uint8_t index;
    for (index = 0U; index < 4U; index++)
    {
        registers[index] = (uint16_t)(bits >> (48U - 16U * index));
    }
}

static ModbusExceptionCode_t ReadAdcConversion(
    uint16_t starting_address, uint16_t quantity, uint16_t *values)
{
    uint16_t image[PRODUCT_MODBUS_ADC_CONVERSION_DEVICE_STRIDE];
    uint8_t cached_device = UINT8_MAX;
    uint16_t index;
    for (index = 0U; index < quantity; index++)
    {
        uint16_t relative = (uint16_t)(starting_address + index -
            PRODUCT_MODBUS_ADC_CONVERSION_BASE_ADDRESS);
        uint8_t device = (uint8_t)(relative / PRODUCT_MODBUS_ADC_CONVERSION_DEVICE_STRIDE);
        uint16_t offset = (uint16_t)(relative % PRODUCT_MODBUS_ADC_CONVERSION_DEVICE_STRIDE);
        if (device != cached_device)
        {
            ProductAdcDriverDiagnostics_t adc;
            const HalAdcConversionDiagnostics_t *conversion;
            if (!ProductAdcDriver_GetDiagnostics(device, &adc))
            {
                return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
            }
            conversion = &adc.conversion_diagnostics;
            (void)memset(image, 0, sizeof(image));
            image[0] = (uint16_t)conversion->result;
            Uint32ToRegisters(conversion->raw_code, &image[1], &image[2]);
            Uint32ToRegisters(conversion->reference_uv, &image[3], &image[4]);
            image[5] = conversion->gain;
            image[6] = conversion->bipolar ? 1U : 0U;
            image[7] = conversion->output_valid ? 1U : 0U;
            Int64ToRegisters(conversion->numerator, &image[8]);
            Int64ToRegisters(conversion->denominator, &image[12]);
            Int64ToRegisters(conversion->quotient, &image[16]);
            Int64ToRegisters(conversion->minimum, &image[20]);
            Int64ToRegisters(conversion->maximum, &image[24]);
            cached_device = device;
        }
        values[index] = image[offset];
    }
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t ReadAdcTrace(
    uint16_t starting_address, uint16_t quantity, uint16_t *values)
{
    uint16_t image[PRODUCT_MODBUS_ADC_TRACE_DEVICE_STRIDE];
    uint8_t cached_device = UINT8_MAX;
    uint16_t index;
    for (index = 0U; index < quantity; index++)
    {
        uint16_t relative = (uint16_t)(starting_address + index -
            PRODUCT_MODBUS_ADC_TRACE_BASE_ADDRESS);
        uint8_t device = (uint8_t)(relative / PRODUCT_MODBUS_ADC_TRACE_DEVICE_STRIDE);
        uint16_t offset = (uint16_t)(relative % PRODUCT_MODBUS_ADC_TRACE_DEVICE_STRIDE);
        if (device != cached_device)
        {
            ProductAdcDriverDiagnostics_t adc;
            ProductSensorConfigurationDiagnostics_t event;
            AnalogInputDiagnostics_t service = {0};
            if (!ProductAdcDriver_GetDiagnostics(device, &adc) ||
                !ProductSensorConfigurationConsumer_GetDiagnostics(device, &event))
            {
                return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
            }
            (void)AnalogInputService_GetDiagnostics(device, &service);
            (void)memset(image, 0, sizeof(image));
            image[0] = (uint16_t)adc.last_configure_source;
            image[1] = (uint16_t)adc.last_configure_stage;
            image[2] = (uint16_t)adc.last_configure_result;
            image[3] = adc.discard_pending ? 1U : 0U;
            Uint32ToRegisters(adc.configure_source_counts[1], &image[4], &image[5]);
            Uint32ToRegisters(adc.configure_source_counts[2], &image[6], &image[7]);
            Uint32ToRegisters(adc.configure_source_counts[3], &image[8], &image[9]);
            Uint32ToRegisters(adc.configure_source_counts[0], &image[10], &image[11]);
            Uint32ToRegisters(event.event_id, &image[12], &image[13]);
            image[14] = event.revision;
            image[15] = event.last_status;
            Uint32ToRegisters(event.configure_attempts, &image[16], &image[17]);
            Uint32ToRegisters(event.apply_failures, &image[18], &image[19]);
            Uint32ToRegisters(event.ack_attempts, &image[20], &image[21]);
            Uint32ToRegisters(adc.first_sample_discards, &image[22], &image[23]);
            Uint32ToRegisters(adc.fault_sample_discards, &image[24], &image[25]);
            image[26] = service.online ? 1U : 0U;
            image[27] = service.consecutive_driver_errors;
            Uint32ToRegisters(service.driver_errors, &image[28], &image[29]);
            Uint32ToRegisters(adc.configure_successes, &image[30], &image[31]);
            Uint32ToRegisters(event.ack_failures, &image[32], &image[33]);
            image[34] = event.stage;
            image[35] = (uint16_t)adc.last_read_stage;
            image[36] = (uint16_t)adc.last_read_result;
            image[37] = (uint16_t)adc.last_read_failure_stage;
            image[38] = (uint16_t)adc.last_read_failure_result;
            image[39] = adc.failure_gain;
            Uint32ToRegisters(adc.failure_reference_uv, &image[40], &image[41]);
            image[42] = adc.failure_channel;
            image[43] = adc.failure_channel_count;
            image[44] = adc.failure_setup_count;
            Uint32ToRegisters(adc.failure_raw_code, &image[45], &image[46]);
            Uint32ToRegisters(adc.read_failures, &image[47], &image[48]);
            image[49] = adc.failure_config_valid ? 1U : 0U;
            Int32ToRegisters(adc.failure_driver_status, &image[50], &image[51]);
            cached_device = device;
        }
        values[index] = image[offset];
    }
    return MODBUS_EXCEPTION_NONE;
}

#endif

static ModbusExceptionCode_t ReadAdcDiagnostics(
    uint16_t startingAddress, uint16_t quantity, uint16_t *values)
{
    ProductAdcDriverDiagnostics_t diagnostics;
    uint8_t cachedDevice = UINT8_MAX;
    uint16_t index;

    for (index = 0U; index < quantity; index++)
    {
        uint16_t relativeAddress = (uint16_t)(
            startingAddress + index -
            PRODUCT_MODBUS_ADC_DIAGNOSTICS_BASE_ADDRESS);
        uint8_t device = (uint8_t)(relativeAddress /
            PRODUCT_MODBUS_ADC_DIAGNOSTICS_DEVICE_STRIDE);
        uint16_t offset = (uint16_t)(relativeAddress %
            PRODUCT_MODBUS_ADC_DIAGNOSTICS_DEVICE_STRIDE);

        if (device != cachedDevice)
        {
            if (!ProductAdcDriver_GetDiagnostics(device, &diagnostics))
            {
                return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
            }
            cachedDevice = device;
        }
        values[index] = ReadAdcDiagnosticValue(&diagnostics, offset);
    }
    return MODBUS_EXCEPTION_NONE;
}

static void BuildFactoryFramImage(uint16_t *registers)
{
    ProductFramBankTestSnapshot_t snapshot;

    (void)memset(registers, 0, 13U * sizeof(registers[0]));
    ProductFramBankTest_GetSnapshot(&snapshot);
    registers[1] = (uint16_t)snapshot.state;
    registers[2] = (uint16_t)snapshot.error;
    registers[3] = snapshot.current_bank;
    registers[4] = snapshot.completed_bank_mask;
    registers[5] = snapshot.failed_bank_mask;
    registers[6] = snapshot.progress_permille;
    Uint32ToRegisters(snapshot.current_address,
                      &registers[7], &registers[8]);
    Uint32ToRegisters(snapshot.failure_address,
                      &registers[9], &registers[10]);
    registers[11] = snapshot.expected_value;
    registers[12] = snapshot.actual_value;
}

static void BuildVersionImage(uint16_t *registers)
{
    registers[0] = (uint16_t)PRODUCT_FIRMWARE_VERSION_U16;
    registers[1] = (uint16_t)PRODUCT_FIRMWARE_VERSION_SUB1_U16;
    registers[2] = (uint16_t)PRODUCT_FIRMWARE_VERSION_SUB2_U16;
    registers[3] =
        (uint16_t)PRODUCT_COMPATIBLE_FIRMWARE_VERSION_MIN_U16;
    registers[4] =
        (uint16_t)PRODUCT_COMPATIBLE_FIRMWARE_VERSION_MAX_U16;
    registers[5] =
        (uint16_t)PRODUCT_COMPATIBLE_PARAMETER_VERSION_MIN_U16;
    registers[6] =
        (uint16_t)PRODUCT_COMPATIBLE_PARAMETER_VERSION_MAX_U16;
    registers[7] =
        (uint16_t)PRODUCT_COMPATIBLE_SOFTWARE_VERSION_MIN_U16;
    registers[8] =
        (uint16_t)PRODUCT_COMPATIBLE_SOFTWARE_VERSION_MAX_U16;
}

static void BuildRegisterImage(
    const product_modbus_register_context_t *registerContext,
    uint8_t channel,
    uint16_t *registers)
{
    FloatToRegisters(registerContext->monitor[channel].unfilteredProcessValue,
                     &registers[0], &registers[1]);
    registers[2] = registerContext->monitor[channel].inputError;
    FloatToRegisters(
        registerContext->activeConfig[channel].filterTimeConstantSeconds,
                     &registers[3], &registers[4]);
    FloatToRegisters(registerContext->monitor[channel].filteredProcessValue,
                     &registers[5], &registers[6]);
    registers[7] = registerContext->activeConfig[channel].sensorType;
    registers[8] = registerContext->activeConfig[channel].cjcSource;
    /* The command key is never echoed back through the register image. */
    registers[9] = 0U;
    registers[10] =
        (uint16_t)registerContext->activeConfig[channel].cjcOffsetCentiC;
}

static void BuildPwmRegisterImage(
    const product_modbus_register_context_t *registerContext,
    uint16_t *registers)
{
    uint8_t channel;

    for (channel = 0U;
         channel < PRODUCT_MODBUS_PWM_CHANNEL_COUNT;
         channel++)
    {
        uint16_t offset =
            (uint16_t)channel * PRODUCT_MODBUS_PWM_CHANNEL_STRIDE;
        registers[offset + PRODUCT_MODBUS_PWM_PERIOD_OFFSET] =
            registerContext->activePwmConfig[channel].periodMs;
        registers[offset + PRODUCT_MODBUS_PWM_DUTY_OFFSET] =
            registerContext->activePwmConfig[channel].dutyPermille;
        registers[offset + PRODUCT_MODBUS_PWM_UPDATE_MODE_OFFSET] =
            registerContext->activePwmConfig[channel].updateMode;
    }
    /* Apply key is write-only. */
    registers[12] = 0U;
    registers[13] = registerContext->pwmConfigurationRevision;
    registers[14] = registerContext->pwmPendingMask;
}

static void BuildDacRegisterImage(
    const product_modbus_register_context_t *registerContext,
    uint16_t *registers)
{
    uint8_t channel;

    for (channel = 0U;
         channel < PRODUCT_MODBUS_DAC_CHANNEL_COUNT;
         channel++)
    {
        registers[channel] = registerContext->activeDacCode[channel];
    }
    registers[4] = 0U; /* Apply key is write-only. */
    registers[5] = registerContext->dacConfigurationRevision;
    registers[6] = registerContext->dacPendingMask;
    registers[7] = registerContext->dacStatus;
    registers[8] = registerContext->dacFailedChannel;
}

static bool BuildDigitalInputImage(uint16_t *registers)
{
    DigitalInputSnapshot_t snapshot;

    if (!DigitalInputService_GetSnapshot(&snapshot))
    {
        return false;
    }
    registers[0] = s_registerContext.dtxDiWritten ?
        s_registerContext.dtxDiMask : snapshot.state_mask;
    registers[1] = snapshot.revision;
    return true;
}

static bool BuildDigitalOutputImage(
    const product_modbus_register_context_t *registerContext,
    uint16_t *registers)
{
    DigitalOutputState_t state;

    if (!DigitalOutputService_GetState(&state))
    {
        return false;
    }
    registers[0] = state.active_mask;
    registers[1] = 0U;
    registers[2] = state.revision;
    registers[3] = registerContext->digitalOutputPendingMask;
    if (state.last_status == DIGITAL_OUTPUT_STATUS_OK)
    {
        registers[4] = PRODUCT_MODBUS_DO_STATUS_READY;
    }
    else if (state.last_status == DIGITAL_OUTPUT_STATUS_ROLLBACK_ERROR)
    {
        registers[4] = PRODUCT_MODBUS_DO_STATUS_ROLLBACK_FAILED;
    }
    else
    {
        registers[4] = PRODUCT_MODBUS_DO_STATUS_APPLY_FAILED;
    }
    registers[5] = state.failed_channel;
    return true;
}

static bool BuildDipSwitchImage(uint16_t *registers)
{
    ProductDipSwitchSnapshot_t snapshot;

    if (!ProductDipSwitchDriver_GetSnapshot(&snapshot))
    {
        return false;
    }
    registers[0] = snapshot.logical_mask;
    registers[1] = snapshot.raw_value;
    registers[2] = snapshot.revision;
    registers[3] = (uint16_t)snapshot.status;
    return true;
}

static void BuildLowVoltageImage(
    const product_modbus_register_context_t *registerContext,
    uint16_t *registers)
{
    const product_low_voltage_monitor_t *monitor =
        &registerContext->lowVoltageMonitor;

    registers[0] = monitor->rawActive ? 1U : 0U;
    registers[1] = monitor->confirmedActive ? 1U : 0U;
    registers[2] = monitor->faultActive ? 1U : 0U;
    registers[3] = monitor->revision;
    Uint32ToRegisters(monitor->interruptCount,
                      &registers[4], &registers[5]);
    registers[6] = monitor->status;
}

static bool BuildRotarySwitchImage(uint16_t *registers)
{
    ProductRotarySwitchSnapshot_t snapshot;

    if (!ProductRotarySwitchDriver_GetSnapshot(&snapshot))
    {
        return false;
    }
    registers[0] = snapshot.position;
    registers[1] = snapshot.raw_value;
    registers[2] = snapshot.revision;
    registers[3] = (uint16_t)snapshot.status;
    return true;
}

static bool IsImmediateSensorTypeAddress(uint16_t address)
{
    return (address >= PRODUCT_MODBUS_SENSOR_TYPE_IMMEDIATE_BASE_ADDRESS) &&
           (address <= PRODUCT_MODBUS_SENSOR_TYPE_IMMEDIATE_LAST_ADDRESS);
}

static bool IsImmediateSensorTypeRange(uint16_t address, uint16_t quantity)
{
    return IsImmediateSensorTypeAddress(address) && (quantity != 0U) &&
        (((uint32_t)address + quantity - 1U) <=
         PRODUCT_MODBUS_SENSOR_TYPE_IMMEDIATE_LAST_ADDRESS);
}

/* The compatibility window is an alternate representation of active values. */
static bool IsDtxAddress(uint16_t address)
{
    return (address >= PRODUCT_MODBUS_DTX_BASE_ADDRESS) &&
           (address <= PRODUCT_MODBUS_DTX_LAST_ADDRESS);
}

static bool IsDtxRange(uint16_t address, uint16_t quantity)
{
    return IsDtxAddress(address) && (quantity != 0U) &&
        (((uint32_t)address + quantity - 1U) <= PRODUCT_MODBUS_DTX_LAST_ADDRESS);
}

static uint16_t DtxPvToRegister(float pv)
{
    float scaled = pv * 10.0F;
    /* Saturate before conversion; casting an out-of-range float is undefined. */
    if (scaled != scaled) return 0U;
    if (scaled >= 32767.0F) return 0x7FFFU;
    if (scaled <= -32768.0F) return 0x8000U;
    return (uint16_t)(int16_t)(scaled + ((scaled < 0.0F) ? -0.5F : 0.5F));
}

static ModbusExceptionCode_t ReadDtxRegisters(
    const product_modbus_register_context_t *ctx,
    uint16_t address, uint16_t quantity, uint16_t *values)
{
    uint16_t index;
    if (!IsDtxRange(address, quantity))
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    for (index = 0U; index < quantity; index++)
    {
        uint16_t current = (uint16_t)(address + index);
        if (current <= 0x490BU)
            values[index] = DtxPvToRegister(ctx->monitor[current - 0x4908U].filteredProcessValue);
        else if (current == 0x490CU)
        {
            uint16_t image[2];
            if (!BuildDigitalInputImage(image)) return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
            values[index] = image[0];
        }
        else if ((current >= 0x4910U) && (current <= 0x4913U))
            values[index] = ctx->activePwmConfig[current - 0x4910U].dutyPermille;
        else if (current == 0x4914U)
        {
            DigitalOutputState_t state;
            if (!DigitalOutputService_GetState(&state)) return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
            values[index] = state.active_mask;
        }
        else if ((current >= 0x4918U) && (current <= 0x491BU))
            values[index] = ctx->activePwmConfig[current - 0x4918U].periodMs;
        else values[index] = ctx->dtxReserved[current - PRODUCT_MODBUS_DTX_BASE_ADDRESS];
    }
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t ReadRegisters(
    void *context,
    uint16_t starting_address,
    uint16_t quantity,
    uint16_t *values)
{
    product_modbus_register_context_t *registerContext =
        (product_modbus_register_context_t *)context;
    uint16_t registerImage[11];
    uint16_t versionImage[9];
    uint16_t factoryImage[14];
    uint16_t diagnosticsImage[15];
    uint16_t systemStatusImage[16];
    uint16_t systemEventImage[12];
    uint16_t snapshotImage[27];
    uint16_t factoryFramImage[13];
    uint16_t pwmImage[15];
    uint16_t dacImage[9];
    uint16_t digitalInputImage[2];
    uint16_t digitalOutputImage[6];
    uint16_t dipSwitchImage[4];
    uint16_t lowVoltageImage[7];
    uint16_t rotarySwitchImage[4];
    uint16_t sourceOffset;
    uint8_t temperatureChannel;
    ModbusSerialRegisterInfo_t serial_information;
    uint16_t index;

    if ((registerContext == NULL) || (values == NULL))
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }

    if (IsImmediateSensorTypeAddress(starting_address))
    {
        if (!IsImmediateSensorTypeRange(starting_address, quantity))
            return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
        for (index = 0U; index < quantity; index++)
        {
            uint8_t channel = (uint8_t)(starting_address + index -
                PRODUCT_MODBUS_SENSOR_TYPE_IMMEDIATE_BASE_ADDRESS);
            values[index] = registerContext->activeConfig[channel].sensorType;
        }
        return MODBUS_EXCEPTION_NONE;
    }

    if (IsDtxAddress(starting_address))
        return ReadDtxRegisters(registerContext, starting_address, quantity, values);

    if (ModbusRegisterAdapter_ResolveSerialAddress(
            starting_address, &serial_information))
    {
        for (index = 0U; index < quantity; index++)
        {
            ModbusExceptionCode_t result =
                ModbusRegisterAdapter_ReadSerialRegister(
                    (uint16_t)(starting_address + index), &values[index]);
            if (result != MODBUS_EXCEPTION_NONE)
            {
                return result;
            }
        }
        return MODBUS_EXCEPTION_NONE;
    }

    if (IsVersionRangeValid(starting_address, quantity))
    {
        BuildVersionImage(versionImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_VERSION_BASE_ADDRESS);
        (void)memcpy(values, &versionImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if ((quantity > 0U) &&
        (starting_address >= PRODUCT_MODBUS_FACTORY_CAL_DATA_BASE_ADDRESS) &&
        (((uint32_t)starting_address + quantity - 1UL) <=
            PRODUCT_MODBUS_FACTORY_CAL_DATA_LAST_ADDRESS))
    {
        return ReadFactoryCalibrationData(starting_address, quantity, values);
    }
    if ((quantity > 0U) &&
        (starting_address >= PRODUCT_MODBUS_FACTORY_CAL_STATUS_BASE_ADDRESS) &&
        ((uint32_t)starting_address + quantity - 1UL <= PRODUCT_MODBUS_FACTORY_CAL_STATUS_LAST_ADDRESS))
    {
        uint16_t status_image[8U];
        BuildFactoryCalibrationStatusImage(status_image);
        memcpy(values, &status_image[starting_address - PRODUCT_MODBUS_FACTORY_CAL_STATUS_BASE_ADDRESS],
               quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsFactoryCalibrationRangeValid(starting_address, quantity))
    {
        BuildFactoryCalibrationImage(factoryImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_FACTORY_CAL_BASE_ADDRESS);
        (void)memcpy(values, &factoryImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsFactoryFramRangeValid(starting_address, quantity))
    {
        BuildFactoryFramImage(factoryFramImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_FACTORY_FRAM_BASE_ADDRESS);
        (void)memcpy(values, &factoryFramImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsDiagnosticsRangeValid(starting_address, quantity))
    {
        BuildDiagnosticsImage(registerContext, diagnosticsImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_DIAGNOSTICS_BASE_ADDRESS);
        (void)memcpy(values, &diagnosticsImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsSystemStatusRangeValid(starting_address, quantity))
    {
        BuildSystemStatusImage(systemStatusImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_SYSTEM_STATUS_BASE_ADDRESS);
        (void)memcpy(values, &systemStatusImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
#if PRODUCT_ADC_DEBUG_ENABLE
    if ((quantity > 0U) &&
        (starting_address >= PRODUCT_MODBUS_ADC_CONVERSION_BASE_ADDRESS) &&
        (((uint32_t)starting_address + quantity - 1UL) <=
            PRODUCT_MODBUS_ADC_CONVERSION_LAST_ADDRESS))
    {
        return ReadAdcConversion(starting_address, quantity, values);
    }
    if ((quantity > 0U) &&
        (starting_address >= PRODUCT_MODBUS_ADC_TRACE_BASE_ADDRESS) &&
        (((uint32_t)starting_address + quantity - 1UL) <=
            PRODUCT_MODBUS_ADC_TRACE_LAST_ADDRESS))
    {
        return ReadAdcTrace(starting_address, quantity, values);
    }
#endif
    if (IsAdcDiagnosticsRangeValid(starting_address, quantity))
    {
        return ReadAdcDiagnostics(starting_address, quantity, values);
    }
    if (IsSystemEventRangeValid(starting_address, quantity))
    {
        BuildSystemEventImage(registerContext, systemEventImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_SYSTEM_EVENT_BASE_ADDRESS);
        (void)memcpy(values, &systemEventImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsSnapshotRangeValid(starting_address, quantity))
    {
        BuildSnapshotImage(registerContext, snapshotImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_SNAPSHOT_BASE_ADDRESS);
        (void)memcpy(values, &snapshotImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsPwmRangeValid(starting_address, quantity))
    {
        BuildPwmRegisterImage(registerContext, pwmImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_PWM_BASE_ADDRESS);
        (void)memcpy(values, &pwmImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsDacRangeValid(starting_address, quantity))
    {
        BuildDacRegisterImage(registerContext, dacImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_DAC_BASE_ADDRESS);
        (void)memcpy(values, &dacImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsDigitalInputRangeValid(starting_address, quantity))
    {
        if (!BuildDigitalInputImage(digitalInputImage))
        {
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_DI_BASE_ADDRESS);
        (void)memcpy(values, &digitalInputImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsDigitalOutputRangeValid(starting_address, quantity))
    {
        if (!BuildDigitalOutputImage(registerContext, digitalOutputImage))
        {
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_DO_BASE_ADDRESS);
        (void)memcpy(values, &digitalOutputImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsDipSwitchRangeValid(starting_address, quantity))
    {
        if (!BuildDipSwitchImage(dipSwitchImage))
        {
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_DIP_SWITCH_BASE_ADDRESS);
        (void)memcpy(values, &dipSwitchImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsLowVoltageRangeValid(starting_address, quantity))
    {
        BuildLowVoltageImage(registerContext, lowVoltageImage);
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_LOW_VOLTAGE_BASE_ADDRESS);
        (void)memcpy(values, &lowVoltageImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (IsRotarySwitchRangeValid(starting_address, quantity))
    {
        if (!BuildRotarySwitchImage(rotarySwitchImage))
        {
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
        sourceOffset = (uint16_t)(starting_address -
                                 PRODUCT_MODBUS_ROTARY_SWITCH_BASE_ADDRESS);
        (void)memcpy(values, &rotarySwitchImage[sourceOffset],
                     (size_t)quantity * sizeof(values[0]));
        return MODBUS_EXCEPTION_NONE;
    }
    if (!ResolveTemperatureRegisterRange(starting_address, quantity,
                                         &temperatureChannel,
                                         &sourceOffset))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }

    BuildRegisterImage(registerContext, temperatureChannel, registerImage);
    (void)memcpy(values, &registerImage[sourceOffset],
                 (size_t)quantity * sizeof(values[0]));
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t ExecuteFactoryCalibrationCommand(uint16_t command)
{
    FactoryCalibrationSnapshot_t snapshot;
    bool success;

    FactoryCalibrationService_GetSnapshot(&snapshot);
    switch (command)
    {
        case PRODUCT_FACTORY_CAL_COMMAND_SELECT:
            success = FactoryCalibrationService_Select(snapshot.input,
                                                        snapshot.profile);
            break;
        case PRODUCT_FACTORY_CAL_COMMAND_CAPTURE_ZERO:
            success = FactoryCalibrationService_CaptureZero();
            break;
        case PRODUCT_FACTORY_CAL_COMMAND_CAPTURE_SPAN:
            success = FactoryCalibrationService_CaptureSpan();
            break;
        case PRODUCT_FACTORY_CAL_COMMAND_APPLY:
            success = FactoryCalibrationService_Apply();
            break;
        case PRODUCT_FACTORY_CAL_COMMAND_ABORT:
            FactoryCalibrationService_Abort();
            success = true;
            break;
        default:
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    if (!success)
    {
        FactoryCalibrationService_GetSnapshot(&snapshot);
        if (snapshot.error == FACTORY_CAL_ERROR_STORAGE)
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }
    return success ? MODBUS_EXCEPTION_NONE : MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
}

static ModbusExceptionCode_t ExecuteFactoryFramCommand(uint16_t command)
{
    ProductFramBankTestSnapshot_t snapshot;

    if (command == PRODUCT_FACTORY_FRAM_COMMAND_ABORT)
    {
        ProductFramBankTest_Abort();
        return MODBUS_EXCEPTION_NONE;
    }
    if (command != PRODUCT_FACTORY_FRAM_COMMAND_START)
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    if (ProductFramBankTest_IsBusy())
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_BUSY;
    }
    if (ProductFramBankTest_Start())
    {
        return MODBUS_EXCEPTION_NONE;
    }
    ProductFramBankTest_GetSnapshot(&snapshot);
    return (snapshot.error == PRODUCT_FRAM_TEST_ERROR_NVM_BUSY) ?
               MODBUS_EXCEPTION_SERVER_DEVICE_BUSY :
               MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
}

static ModbusExceptionCode_t ApplyPendingConfiguration(
    product_modbus_register_context_t *registerContext,
    uint8_t channel,
    uint16_t applyKey)
{
    product_temperature_input_config_t oldConfig;
    EventTemperatureInputConfiguration_t oldEventConfig;
    EventTemperatureInputConfiguration_t newEventConfig;
    uint32_t changedMask = 0U;
    uint16_t oldRevision;
    uint16_t newRevision;

    if (applyKey != PRODUCT_MODBUS_APPLY_KEY_VALUE)
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }

    if ((channel >= PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) ||
        !registerContext->pendingDirty[channel])
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }

    if (registerContext->activeConfig[channel].filterTimeConstantSeconds !=
        registerContext->pendingConfig[channel].filterTimeConstantSeconds)
    {
        changedMask |=
            EVENT_TEMPERATURE_INPUT_CHANGE_FILTER_TIME_CONSTANT;
    }
    if (registerContext->activeConfig[channel].sensorType !=
        registerContext->pendingConfig[channel].sensorType)
    {
        changedMask |= EVENT_TEMPERATURE_INPUT_CHANGE_SENSOR_TYPE;
    }
    if (registerContext->activeConfig[channel].cjcSource !=
        registerContext->pendingConfig[channel].cjcSource)
    {
        changedMask |= EVENT_TEMPERATURE_INPUT_CHANGE_CJC_SOURCE;
    }
    if (registerContext->activeConfig[channel].cjcOffsetCentiC !=
        registerContext->pendingConfig[channel].cjcOffsetCentiC)
    {
        changedMask |= EVENT_TEMPERATURE_INPUT_CHANGE_CJC_OFFSET;
    }
    if (changedMask == 0U)
    {
        registerContext->pendingDirty[channel] = false;
        return MODBUS_EXCEPTION_NONE;
    }

    if (EventService_IsTemperatureInputConfigurationChangedPending(
            channel))
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }

    oldConfig = registerContext->activeConfig[channel];
    oldRevision = registerContext->configurationRevision[channel];
    oldEventConfig.filter_time_constant_seconds =
        oldConfig.filterTimeConstantSeconds;
    oldEventConfig.sensor_type = oldConfig.sensorType;
    oldEventConfig.cjc_source = oldConfig.cjcSource;
    oldEventConfig.cjc_offset_centi_c = oldConfig.cjcOffsetCentiC;
    newEventConfig.filter_time_constant_seconds =
        registerContext->pendingConfig[channel].filterTimeConstantSeconds;
    newEventConfig.sensor_type =
        registerContext->pendingConfig[channel].sensorType;
    newEventConfig.cjc_source =
        registerContext->pendingConfig[channel].cjcSource;
    newEventConfig.cjc_offset_centi_c =
        registerContext->pendingConfig[channel].cjcOffsetCentiC;

    {
        float minimum;
        float maximum;
        bool inputEnabled;
        if (!ProductTemperatureRangeResolver_Resolve(
                &newEventConfig, &minimum, &maximum, &inputEnabled, NULL) ||
            (inputEnabled && !(minimum <= maximum)))
        {
            /* Linked-field validation failed: retain Pending for correction. */
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
    }

    newRevision = (uint16_t)(oldRevision + 1U);
    if (newRevision == 0U)
    {
        newRevision = 1U;
    }

    registerContext->activeConfig[channel] =
        registerContext->pendingConfig[channel];
    registerContext->configurationRevision[channel] = newRevision;
    if (!EventService_RaiseTemperatureInputConfigurationChanged(
            channel,
            newRevision,
            changedMask,
            &oldEventConfig,
            &newEventConfig,
            NULL))
    {
        registerContext->activeConfig[channel] = oldConfig;
        registerContext->configurationRevision[channel] = oldRevision;
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }

    registerContext->pendingDirty[channel] = false;
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t WriteImmediateSensorTypes(
    product_modbus_register_context_t *ctx, uint16_t address,
    const uint16_t *values, uint16_t quantity)
{
    uint16_t index;
    if (!IsImmediateSensorTypeRange(address, quantity))
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;

    /* Validate every requested channel before emitting any configuration event.
     * Events have independent per-channel slots and are consumed in foreground. */
    for (index = 0U; index < quantity; index++)
    {
        if (!IsSensorTypeValid(values[index]))
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    for (index = 0U; index < quantity; index++)
    {
        uint8_t channel = (uint8_t)(address + index -
            PRODUCT_MODBUS_SENSOR_TYPE_IMMEDIATE_BASE_ADDRESS);
        const product_temperature_input_config_t *active = &ctx->activeConfig[channel];
        EventTemperatureInputConfiguration_t candidate;
        float minimum, maximum;
        bool enabled;
        if ((values[index] != active->sensorType) &&
            EventService_IsTemperatureInputConfigurationChangedPending(channel))
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        candidate.filter_time_constant_seconds = active->filterTimeConstantSeconds;
        candidate.sensor_type = values[index];
        candidate.cjc_source = active->cjcSource;
        candidate.cjc_offset_centi_c = active->cjcOffsetCentiC;
        if (!ProductTemperatureRangeResolver_Resolve(
                &candidate, &minimum, &maximum, &enabled, NULL) ||
            (enabled && !(minimum <= maximum)))
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    for (index = 0U; index < quantity; index++)
    {
        uint8_t channel = (uint8_t)(address + index -
            PRODUCT_MODBUS_SENSOR_TYPE_IMMEDIATE_BASE_ADDRESS);
        product_temperature_input_config_t saved = ctx->pendingConfig[channel];
        bool savedDirty = ctx->pendingDirty[channel];
        ModbusExceptionCode_t result;

        /* Apply only this Sensor Type, preserving staged filter/CJC settings. */
        ctx->pendingConfig[channel] = ctx->activeConfig[channel];
        ctx->pendingConfig[channel].sensorType = values[index];
        ctx->pendingDirty[channel] = true;
        result = ApplyPendingConfiguration(ctx, channel, PRODUCT_MODBUS_APPLY_KEY_VALUE);
        ctx->pendingConfig[channel] = saved;
        if (result != MODBUS_EXCEPTION_NONE)
        {
            ctx->pendingDirty[channel] = savedDirty;
            return result;
        }
        ctx->pendingConfig[channel].sensorType = values[index];
        ctx->pendingDirty[channel] =
            (saved.filterTimeConstantSeconds != ctx->activeConfig[channel].filterTimeConstantSeconds) ||
            (saved.cjcSource != ctx->activeConfig[channel].cjcSource) ||
            (saved.cjcOffsetCentiC != ctx->activeConfig[channel].cjcOffsetCentiC);
    }
    return MODBUS_EXCEPTION_NONE;
}

static PwmOutputStatus_t ApplyOnePwmConfiguration(
    uint8_t channel,
    const product_pwm_output_config_t *config)
{
    PwmOutputPeriodUpdateMode_t updateMode =
        (config->updateMode == PRODUCT_MODBUS_PWM_UPDATE_IMMEDIATE) ?
        PWM_OUTPUT_PERIOD_UPDATE_IMMEDIATE :
        PWM_OUTPUT_PERIOD_UPDATE_NEXT_CYCLE;
    PwmOutputStatus_t status;

    if (updateMode == PWM_OUTPUT_PERIOD_UPDATE_IMMEDIATE)
    {
        status = PwmOutputService_SetCommand(
            channel, config->dutyPermille);
        if (status != PWM_OUTPUT_STATUS_OK)
        {
            return status;
        }
        return PwmOutputService_SetPeriod(
            channel, config->periodMs, updateMode);
    }

    status = PwmOutputService_SetPeriod(
        channel, config->periodMs, updateMode);
    if (status != PWM_OUTPUT_STATUS_OK)
    {
        return status;
    }
    return PwmOutputService_SetCommand(channel, config->dutyPermille);
}

static ModbusExceptionCode_t ApplyPendingPwmConfiguration(
    product_modbus_register_context_t *registerContext,
    uint16_t applyKey)
{
    uint8_t channel;
    uint16_t effectiveMask = 0U;

    if ((applyKey != PRODUCT_MODBUS_PWM_APPLY_KEY_VALUE) ||
        (registerContext->pwmPendingMask == 0U))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }

    for (channel = 0U;
         channel < PRODUCT_MODBUS_PWM_CHANNEL_COUNT;
         channel++)
    {
        uint16_t channelMask = (uint16_t)(1UL << channel);
        const product_pwm_output_config_t *active =
            &registerContext->activePwmConfig[channel];
        const product_pwm_output_config_t *pending =
            &registerContext->pendingPwmConfig[channel];

        if (((registerContext->pwmPendingMask & channelMask) != 0U) &&
            ((active->periodMs != pending->periodMs) ||
             (active->dutyPermille != pending->dutyPermille) ||
             (active->updateMode != pending->updateMode)))
        {
            effectiveMask |= channelMask;
        }
    }
    if (effectiveMask == 0U)
    {
        registerContext->pwmPendingMask = 0U;
        return MODBUS_EXCEPTION_NONE;
    }

    for (channel = 0U;
         channel < PRODUCT_MODBUS_PWM_CHANNEL_COUNT;
         channel++)
    {
        uint16_t channelMask = (uint16_t)(1UL << channel);
        if ((effectiveMask & channelMask) == 0U)
        {
            continue;
        }
        if (ApplyOnePwmConfiguration(
                channel,
                &registerContext->pendingPwmConfig[channel]) !=
            PWM_OUTPUT_STATUS_OK)
        {
            uint8_t rollbackChannel;
            for (rollbackChannel = 0U;
                 rollbackChannel <= channel;
                 rollbackChannel++)
            {
                uint16_t rollbackMask =
                    (uint16_t)(1UL << rollbackChannel);
                if ((effectiveMask & rollbackMask) != 0U)
                {
                    product_pwm_output_config_t rollbackConfig =
                        registerContext->activePwmConfig[rollbackChannel];
                    rollbackConfig.updateMode =
                        PRODUCT_MODBUS_PWM_UPDATE_IMMEDIATE;
                    (void)ApplyOnePwmConfiguration(
                        rollbackChannel, &rollbackConfig);
                }
            }
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
    }

    for (channel = 0U;
         channel < PRODUCT_MODBUS_PWM_CHANNEL_COUNT;
         channel++)
    {
        uint16_t channelMask = (uint16_t)(1UL << channel);
        if ((effectiveMask & channelMask) != 0U)
        {
            registerContext->activePwmConfig[channel] =
                registerContext->pendingPwmConfig[channel];
        }
    }
    registerContext->pwmPendingMask = 0U;
    registerContext->pwmConfigurationRevision++;
    if (registerContext->pwmConfigurationRevision == 0U)
    {
        registerContext->pwmConfigurationRevision = 1U;
    }
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t StagePwmRegister(
    product_modbus_register_context_t *registerContext,
    uint16_t address,
    uint16_t value)
{
    uint16_t offset = (uint16_t)(address -
                                 PRODUCT_MODBUS_PWM_BASE_ADDRESS);
    uint8_t channel =
        (uint8_t)(offset / PRODUCT_MODBUS_PWM_CHANNEL_STRIDE);
    uint16_t field = offset % PRODUCT_MODBUS_PWM_CHANNEL_STRIDE;

    if ((channel >= PRODUCT_MODBUS_PWM_CHANNEL_COUNT) ||
        !IsPwmConfigValueValid(field, value))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }

    if (field == PRODUCT_MODBUS_PWM_PERIOD_OFFSET)
    {
        registerContext->pendingPwmConfig[channel].periodMs = value;
    }
    else if (field == PRODUCT_MODBUS_PWM_DUTY_OFFSET)
    {
        registerContext->pendingPwmConfig[channel].dutyPermille = value;
    }
    else
    {
        registerContext->pendingPwmConfig[channel].updateMode = value;
    }
    registerContext->pwmPendingMask |= (uint16_t)(1UL << channel);
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t StageDacRegister(
    product_modbus_register_context_t *registerContext,
    uint16_t address,
    uint16_t value)
{
    uint16_t offset = (uint16_t)(address -
                                 PRODUCT_MODBUS_DAC_BASE_ADDRESS);

    if (offset >= PRODUCT_MODBUS_DAC_CHANNEL_COUNT)
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }
    registerContext->pendingDacCode[offset] = value;
    registerContext->dacPendingMask |= (uint16_t)(1UL << offset);
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t ApplyPendingDacCodes(
    product_modbus_register_context_t *registerContext,
    uint16_t applyKey)
{
    uint8_t channel;
    uint16_t effectiveMask = 0U;

    if ((applyKey != PRODUCT_MODBUS_DAC_APPLY_KEY_VALUE) ||
        (registerContext->dacPendingMask == 0U))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }

    for (channel = 0U;
         channel < PRODUCT_MODBUS_DAC_CHANNEL_COUNT;
         channel++)
    {
        uint16_t channelMask = (uint16_t)(1UL << channel);
        if (((registerContext->dacPendingMask & channelMask) != 0U) &&
            (registerContext->activeDacCode[channel] !=
             registerContext->pendingDacCode[channel]))
        {
            effectiveMask |= channelMask;
        }
    }
    if (effectiveMask == 0U)
    {
        registerContext->dacPendingMask = 0U;
        registerContext->dacStatus = PRODUCT_MODBUS_DAC_STATUS_READY;
        registerContext->dacFailedChannel =
            PRODUCT_MODBUS_DAC_FAILED_CHANNEL_NONE;
        return MODBUS_EXCEPTION_NONE;
    }

    for (channel = 0U;
         channel < PRODUCT_MODBUS_DAC_CHANNEL_COUNT;
         channel++)
    {
        uint16_t channelMask = (uint16_t)(1UL << channel);
        if ((effectiveMask & channelMask) == 0U)
        {
            continue;
        }
        if (!BspAnalogOutput_WriteCode(
                (BspAnalogOutput_t)channel,
                registerContext->pendingDacCode[channel]))
        {
            uint8_t rollbackChannel;
            bool rollbackFailed = false;

            registerContext->dacStatus =
                PRODUCT_MODBUS_DAC_STATUS_APPLY_FAILED;
            registerContext->dacFailedChannel = channel;
            for (rollbackChannel = 0U;
                 rollbackChannel <= channel;
                 rollbackChannel++)
            {
                uint16_t rollbackMask =
                    (uint16_t)(1UL << rollbackChannel);
                if (((effectiveMask & rollbackMask) != 0U) &&
                    !BspAnalogOutput_WriteCode(
                        (BspAnalogOutput_t)rollbackChannel,
                        registerContext->activeDacCode[rollbackChannel]))
                {
                    rollbackFailed = true;
                }
            }
            if (rollbackFailed)
            {
                registerContext->dacStatus =
                    PRODUCT_MODBUS_DAC_STATUS_ROLLBACK_FAILED;
            }
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
    }

    for (channel = 0U;
         channel < PRODUCT_MODBUS_DAC_CHANNEL_COUNT;
         channel++)
    {
        uint16_t channelMask = (uint16_t)(1UL << channel);
        if ((effectiveMask & channelMask) != 0U)
        {
            registerContext->activeDacCode[channel] =
                registerContext->pendingDacCode[channel];
        }
    }
    registerContext->dacPendingMask = 0U;
    registerContext->dacConfigurationRevision++;
    if (registerContext->dacConfigurationRevision == 0U)
    {
        registerContext->dacConfigurationRevision = 1U;
    }
    registerContext->dacStatus = PRODUCT_MODBUS_DAC_STATUS_READY;
    registerContext->dacFailedChannel =
        PRODUCT_MODBUS_DAC_FAILED_CHANNEL_NONE;
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t StageDigitalOutput(
    product_modbus_register_context_t *registerContext,
    uint16_t address,
    uint16_t value)
{
    if (address != PRODUCT_MODBUS_DO_STATE_MASK_ADDRESS)
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }
    if ((value & (uint16_t)~PRODUCT_MODBUS_DO_VALID_MASK) != 0U)
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    registerContext->pendingDigitalOutputMask = value;
    registerContext->digitalOutputPendingMask = PRODUCT_MODBUS_DO_VALID_MASK;
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t ApplyPendingDigitalOutputs(
    product_modbus_register_context_t *registerContext,
    uint16_t applyKey)
{
    DigitalOutputState_t state;
    uint16_t targetMask;

    if ((applyKey != PRODUCT_MODBUS_DO_APPLY_KEY_VALUE) ||
        (registerContext->digitalOutputPendingMask == 0U))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    if (!DigitalOutputService_GetState(&state))
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }
    targetMask = registerContext->pendingDigitalOutputMask;
    if (DigitalOutputService_SetMask(targetMask) != DIGITAL_OUTPUT_STATUS_OK)
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }
    registerContext->digitalOutputPendingMask = 0U;
    return MODBUS_EXCEPTION_NONE;
}

static bool DtxMvToDacCode(uint8_t channel, uint16_t mv, uint16_t *code)
{
    static const uint16_t minimum[PRODUCT_DAC_CHANNEL_COUNT] = PRODUCT_DAC_MV_MIN_CODES;
    static const uint16_t maximum[PRODUCT_DAC_CHANNEL_COUNT] = PRODUCT_DAC_MV_MAX_CODES;
    uint32_t span;
    if ((channel >= PRODUCT_DAC_CHANNEL_COUNT) || (mv > 1000U) ||
        (minimum[channel] > maximum[channel])) return false;
    span = (uint32_t)maximum[channel] - minimum[channel];
    *code = (uint16_t)(minimum[channel] + (span * mv + 500U) / 1000U);
    return true;
}

static void RollbackDtxPwm(const product_modbus_register_context_t *ctx, uint16_t mask)
{
    uint8_t channel;
    for (channel = 0U; channel < PRODUCT_MODBUS_PWM_CHANNEL_COUNT; channel++)
    {
        if ((mask & (1U << channel)) != 0U)
        {
            product_pwm_output_config_t old = ctx->activePwmConfig[channel];
            old.updateMode = PRODUCT_MODBUS_PWM_UPDATE_IMMEDIATE;
            (void)ApplyOnePwmConfiguration(channel, &old);
        }
    }
}

static bool RollbackDtxDac(const product_modbus_register_context_t *ctx, uint16_t mask)
{
    uint8_t channel;
    bool success = true;
    for (channel = 0U; channel < PRODUCT_MODBUS_DAC_CHANNEL_COUNT; channel++)
    {
        if (((mask & (1U << channel)) != 0U) &&
            !BspAnalogOutput_WriteCode((BspAnalogOutput_t)channel, ctx->activeDacCode[channel]))
            success = false;
    }
    return success;
}

static ModbusExceptionCode_t WriteDtxRegisters(
    product_modbus_register_context_t *ctx,
    uint16_t address, const uint16_t *values, uint16_t quantity)
{
    product_modbus_register_context_t staged = *ctx;
    uint16_t index, pwmMask = 0U, appliedMask = 0U;
    uint16_t dacMask = 0U, appliedDacMask = 0U;
    bool writeDo = false;
    uint16_t doMask = 0U;
    uint8_t channel;
    if (!IsDtxRange(address, quantity)) return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;

    /* Validate the whole FC10 request before changing any software or hardware. */
    for (index = 0U; index < quantity; index++)
    {
        uint16_t current = (uint16_t)(address + index);
        uint16_t value = values[index];
        if ((current == 0x490CU) || (current == 0x4914U))
        {
            if ((value & 0xFFF0U) != 0U) return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        if ((current >= 0x4910U) && (current <= 0x4913U) &&
            !IsPwmConfigValueValid(PRODUCT_MODBUS_PWM_DUTY_OFFSET, value))
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        if ((current >= 0x4918U) && (current <= 0x491BU) &&
            !IsPwmConfigValueValid(PRODUCT_MODBUS_PWM_PERIOD_OFFSET, value))
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;

        if (current <= 0x490BU)
        {
            int32_t signedValue = (value < 0x8000U) ? (int32_t)value : (int32_t)value - 65536L;
            staged.monitor[current - 0x4908U].filteredProcessValue = (float)signedValue / 10.0F;
        }
        else if (current == 0x490CU)
        {
            staged.dtxDiMask = value;
            staged.dtxDiWritten = true;
        }
        else if ((current >= 0x4910U) && (current <= 0x4913U))
        {
            channel = (uint8_t)(current - 0x4910U);
            uint16_t code;
            if (!DtxMvToDacCode(channel, value, &code))
                return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
            staged.activeDacCode[channel] = code;
            staged.pendingDacCode[channel] = code;
            staged.dacPendingMask &= (uint16_t)~(1U << channel);
            dacMask |= (uint16_t)(1U << channel);
            staged.activePwmConfig[channel].dutyPermille = value;
            staged.pendingPwmConfig[channel].dutyPermille = value;
            pwmMask |= (uint16_t)(1U << channel);
        }
        else if (current == 0x4914U)
        {
            writeDo = true;
            doMask = value;
            staged.pendingDigitalOutputMask = value;
            staged.digitalOutputPendingMask = 0U;
        }
        else if ((current >= 0x4918U) && (current <= 0x491BU))
        {
            channel = (uint8_t)(current - 0x4918U);
            staged.activePwmConfig[channel].periodMs = value;
            staged.pendingPwmConfig[channel].periodMs = value;
            pwmMask |= (uint16_t)(1U << channel);
        }
        else staged.dtxReserved[current - PRODUCT_MODBUS_DTX_BASE_ADDRESS] = value;
    }

    for (channel = 0U; channel < PRODUCT_MODBUS_PWM_CHANNEL_COUNT; channel++)
    {
        uint16_t bit = (uint16_t)(1U << channel);
        if ((pwmMask & bit) == 0U) continue;
        if ((ctx->activePwmConfig[channel].periodMs != staged.activePwmConfig[channel].periodMs) ||
            (ctx->activePwmConfig[channel].dutyPermille != staged.activePwmConfig[channel].dutyPermille))
        {
            /* Include a partially updated channel in rollback on driver error. */
            appliedMask |= bit;
            if (ApplyOnePwmConfiguration(channel, &staged.activePwmConfig[channel]) != PWM_OUTPUT_STATUS_OK)
            {
                RollbackDtxPwm(ctx, appliedMask);
                return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
            }
        }
        /* Reconcile only the written fields; leave other pending changes staged. */
        if ((staged.activePwmConfig[channel].periodMs == staged.pendingPwmConfig[channel].periodMs) &&
            (staged.activePwmConfig[channel].dutyPermille == staged.pendingPwmConfig[channel].dutyPermille) &&
            (staged.activePwmConfig[channel].updateMode == staged.pendingPwmConfig[channel].updateMode))
            staged.pwmPendingMask &= (uint16_t)~bit;
        else staged.pwmPendingMask |= bit;
    }
    for (channel = 0U; channel < PRODUCT_MODBUS_DAC_CHANNEL_COUNT; channel++)
    {
        uint16_t bit = (uint16_t)(1U << channel);
        if (((dacMask & bit) == 0U) ||
            (staged.activeDacCode[channel] == ctx->activeDacCode[channel])) continue;
        appliedDacMask |= bit;
        if (!BspAnalogOutput_WriteCode((BspAnalogOutput_t)channel, staged.activeDacCode[channel]))
        {
            bool restored = RollbackDtxDac(ctx, appliedDacMask);
            RollbackDtxPwm(ctx, appliedMask);
            ctx->dacStatus = restored ? PRODUCT_MODBUS_DAC_STATUS_APPLY_FAILED :
                PRODUCT_MODBUS_DAC_STATUS_ROLLBACK_FAILED;
            ctx->dacFailedChannel = channel;
            return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
    }
    if (writeDo && (DigitalOutputService_SetMask(doMask) != DIGITAL_OUTPUT_STATUS_OK))
    {
        bool restored = RollbackDtxDac(ctx, appliedDacMask);
        RollbackDtxPwm(ctx, appliedMask);
        if (!restored) ctx->dacStatus = PRODUCT_MODBUS_DAC_STATUS_ROLLBACK_FAILED;
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }
    if (dacMask != 0U)
    {
        staged.dacStatus = PRODUCT_MODBUS_DAC_STATUS_READY;
        staged.dacFailedChannel = PRODUCT_MODBUS_DAC_FAILED_CHANNEL_NONE;
    }
    if (appliedDacMask != 0U)
    {
        staged.dacConfigurationRevision++;
        if (staged.dacConfigurationRevision == 0U) staged.dacConfigurationRevision = 1U;
    }
    if (appliedMask != 0U)
    {
        staged.pwmConfigurationRevision++;
        if (staged.pwmConfigurationRevision == 0U) staged.pwmConfigurationRevision = 1U;
    }
    *ctx = staged;
    return MODBUS_EXCEPTION_NONE;
}

static ModbusExceptionCode_t WriteSingleRegister(
    void *context,
    uint16_t address,
    uint16_t value)
{
    product_modbus_register_context_t *registerContext =
        (product_modbus_register_context_t *)context;
    ModbusSerialRegisterInfo_t serial_information;
    uint8_t temperatureChannel;
    uint16_t temperatureOffset;

    if (registerContext == NULL)
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }

    if (IsImmediateSensorTypeAddress(address))
        return WriteImmediateSensorTypes(registerContext, address, &value, 1U);

    if (IsDtxAddress(address))
        return WriteDtxRegisters(registerContext, address, &value, 1U);

    if (ModbusRegisterAdapter_ResolveSerialAddress(
            address, &serial_information))
    {
        return WriteProductSerialRegister(address, value);
    }

    if (address == PRODUCT_MODBUS_FACTORY_CAL_UNLOCK1_ADDRESS)
    {
        FactoryCalibrationService_SetUnlockKey1(value);
        return MODBUS_EXCEPTION_NONE;
    }
    if (address == PRODUCT_MODBUS_FACTORY_CAL_UNLOCK2_ADDRESS)
    {
        FactoryCalibrationService_SetUnlockKey2(value);
        return MODBUS_EXCEPTION_NONE;
    }
    if (address == PRODUCT_MODBUS_FACTORY_CAL_INPUT_ADDRESS)
    {
        FactoryCalibrationSnapshot_t snapshot;
        FactoryCalibrationService_GetSnapshot(&snapshot);
        if (value >= PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT)
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        return FactoryCalibrationService_Select(
                   (uint8_t)value, snapshot.profile) ?
                   MODBUS_EXCEPTION_NONE : MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    if (address == PRODUCT_MODBUS_FACTORY_CAL_PROFILE_ADDRESS)
    {
        FactoryCalibrationSnapshot_t snapshot;
        FactoryCalibrationService_GetSnapshot(&snapshot);
        return FactoryCalibrationService_Select(
                   snapshot.input, (FactoryCalibrationProfile_t)value) ?
                   MODBUS_EXCEPTION_NONE : MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
    }
    if (address == PRODUCT_MODBUS_FACTORY_CAL_COMMAND_ADDRESS)
    {
        return ExecuteFactoryCalibrationCommand(value);
    }
    if (address == PRODUCT_MODBUS_FACTORY_FRAM_COMMAND_ADDRESS)
    {
        return ExecuteFactoryFramCommand(value);
    }

    if (address == PRODUCT_MODBUS_DIAGNOSTICS_FAULT_INDEX_ADDRESS)
    {
        if (value >= FaultService_GetActiveCount())
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->diagnosticFaultIndex = value;
        return MODBUS_EXCEPTION_NONE;
    }
    if (address == PRODUCT_MODBUS_SYSTEM_EVENT_INDEX_ADDRESS)
    {
        if (value >= SystemEventService_GetCount())
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->systemEventIndex = value;
        return MODBUS_EXCEPTION_NONE;
    }
    if (address == PRODUCT_MODBUS_SNAPSHOT_INDEX_ADDRESS)
    {
        if (value >= SnapshotService_GetCount())
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->snapshotIndex = value;
        return MODBUS_EXCEPTION_NONE;
    }

    if ((address >= PRODUCT_MODBUS_PWM_BASE_ADDRESS) &&
        (address < PRODUCT_MODBUS_PWM_APPLY_KEY_ADDRESS))
    {
        return StagePwmRegister(registerContext, address, value);
    }
    if (address == PRODUCT_MODBUS_PWM_APPLY_KEY_ADDRESS)
    {
        return ApplyPendingPwmConfiguration(registerContext, value);
    }
    if ((address >= PRODUCT_MODBUS_DAC_BASE_ADDRESS) &&
        (address < PRODUCT_MODBUS_DAC_APPLY_KEY_ADDRESS))
    {
        return StageDacRegister(registerContext, address, value);
    }
    if (address == PRODUCT_MODBUS_DAC_APPLY_KEY_ADDRESS)
    {
        return ApplyPendingDacCodes(registerContext, value);
    }
    if ((address >= PRODUCT_MODBUS_DO_BASE_ADDRESS) &&
        (address < PRODUCT_MODBUS_DO_APPLY_KEY_ADDRESS))
    {
        return StageDigitalOutput(registerContext, address, value);
    }
    if (address == PRODUCT_MODBUS_DO_APPLY_KEY_ADDRESS)
    {
        return ApplyPendingDigitalOutputs(registerContext, value);
    }

    if (!ResolveTemperatureRegisterRange(address, 1U, &temperatureChannel,
                                         &temperatureOffset))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }

    if (temperatureOffset == 7U)
    {
        if (!IsSensorTypeValid(value))
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->pendingConfig[temperatureChannel].sensorType = value;
        registerContext->pendingDirty[temperatureChannel] = true;
        return MODBUS_EXCEPTION_NONE;
    }

    if (temperatureOffset == 8U)
    {
        if (value > EVENT_CJC_SOURCE_EXTERNAL_2)
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->pendingConfig[temperatureChannel].cjcSource = value;
        registerContext->pendingDirty[temperatureChannel] = true;
        return MODBUS_EXCEPTION_NONE;
    }

    if (temperatureOffset == 9U)
    {
        return ApplyPendingConfiguration(registerContext, temperatureChannel,
                                         value);
    }

    if (temperatureOffset == 10U)
    {
        int16_t cjcOffset = (int16_t)value;
        if ((cjcOffset < EVENT_CJC_OFFSET_MIN_CENTI_C) ||
            (cjcOffset > EVENT_CJC_OFFSET_MAX_CENTI_C))
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->pendingConfig[temperatureChannel].cjcOffsetCentiC =
            cjcOffset;
        registerContext->pendingDirty[temperatureChannel] = true;
        return MODBUS_EXCEPTION_NONE;
    }

    return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
}

static ModbusExceptionCode_t WriteMultipleRegisters(
    void *context,
    uint16_t starting_address,
    const uint16_t *values,
    uint16_t quantity)
{
    product_modbus_register_context_t *registerContext =
        (product_modbus_register_context_t *)context;
    product_temperature_input_config_t pendingConfig;
    float filterTimeConstant;
    ModbusSerialRegisterInfo_t serial_information;
    uint8_t temperatureChannel;
    uint16_t temperatureOffset;

    if ((registerContext == NULL) || (values == NULL))
    {
        return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
    }

    if (IsImmediateSensorTypeAddress(starting_address))
        return WriteImmediateSensorTypes(registerContext, starting_address, values, quantity);

    if (IsDtxAddress(starting_address))
        return WriteDtxRegisters(registerContext, starting_address, values, quantity);

    if (ModbusRegisterAdapter_ResolveSerialAddress(
            starting_address, &serial_information))
    {
        uint16_t index;
        for (index = 0U; index < quantity; index++)
        {
            ModbusSerialRegisterInfo_t item;
            uint16_t address = (uint16_t)(starting_address + index);
            if (!ModbusRegisterAdapter_ResolveSerialAddress(address, &item) ||
                (item.port != serial_information.port) ||
                (item.field == MODBUS_SERIAL_REGISTER_ROLE) ||
                ((item.port == 1U) &&
                 (item.field == MODBUS_SERIAL_REGISTER_UNIT_ID)) ||
                (item.access == MODBUS_REGISTER_ACCESS_READ_ONLY) ||
                ((item.field == MODBUS_SERIAL_REGISTER_PROTOCOL) &&
                 (values[index] !=
                  (uint16_t)SERIAL_PROTOCOL_MODBUS_RTU) &&
                 (values[index] !=
                  (uint16_t)SERIAL_PROTOCOL_MODBUS_ASCII)) ||
                !ModbusRegisterAdapter_IsSerialValueValid(
                    item.field, values[index]))
            {
                return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
            }
        }
        for (index = 0U; index < quantity; index++)
        {
            ModbusExceptionCode_t result = WriteProductSerialRegister(
                (uint16_t)(starting_address + index), values[index]);
            if (result != MODBUS_EXCEPTION_NONE)
            {
                return result;
            }
        }
        return MODBUS_EXCEPTION_NONE;
    }

    if (IsPwmRangeValid(starting_address, quantity))
    {
        product_modbus_register_context_t stagedContext = *registerContext;
        bool applyRequested = false;
        uint16_t index;

        for (index = 0U; index < quantity; index++)
        {
            uint16_t address = (uint16_t)(starting_address + index);
            ModbusExceptionCode_t result;

            if (address < PRODUCT_MODBUS_PWM_APPLY_KEY_ADDRESS)
            {
                result = StagePwmRegister(
                    &stagedContext, address, values[index]);
                if (result != MODBUS_EXCEPTION_NONE)
                {
                    return result;
                }
            }
            else if ((address == PRODUCT_MODBUS_PWM_APPLY_KEY_ADDRESS) &&
                     (index == (uint16_t)(quantity - 1U)) &&
                     (values[index] == PRODUCT_MODBUS_PWM_APPLY_KEY_VALUE))
            {
                applyRequested = true;
            }
            else
            {
                return (address <= PRODUCT_MODBUS_PWM_APPLY_KEY_ADDRESS) ?
                    MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE :
                    MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
            }
        }

        (void)memcpy(registerContext->pendingPwmConfig,
                     stagedContext.pendingPwmConfig,
                     sizeof(registerContext->pendingPwmConfig));
        registerContext->pwmPendingMask = stagedContext.pwmPendingMask;
        if (applyRequested)
        {
            return ApplyPendingPwmConfiguration(
                registerContext, PRODUCT_MODBUS_PWM_APPLY_KEY_VALUE);
        }
        return MODBUS_EXCEPTION_NONE;
    }

    if (IsDacRangeValid(starting_address, quantity))
    {
        product_modbus_register_context_t stagedContext = *registerContext;
        bool applyRequested = false;
        uint16_t index;

        for (index = 0U; index < quantity; index++)
        {
            uint16_t address = (uint16_t)(starting_address + index);
            ModbusExceptionCode_t result;

            if (address < PRODUCT_MODBUS_DAC_APPLY_KEY_ADDRESS)
            {
                result = StageDacRegister(
                    &stagedContext, address, values[index]);
                if (result != MODBUS_EXCEPTION_NONE)
                {
                    return result;
                }
            }
            else if ((address == PRODUCT_MODBUS_DAC_APPLY_KEY_ADDRESS) &&
                     (index == (uint16_t)(quantity - 1U)) &&
                     (values[index] == PRODUCT_MODBUS_DAC_APPLY_KEY_VALUE))
            {
                applyRequested = true;
            }
            else
            {
                return (address <= PRODUCT_MODBUS_DAC_APPLY_KEY_ADDRESS) ?
                    MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE :
                    MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
            }
        }

        (void)memcpy(registerContext->pendingDacCode,
                     stagedContext.pendingDacCode,
                     sizeof(registerContext->pendingDacCode));
        registerContext->dacPendingMask = stagedContext.dacPendingMask;
        if (applyRequested)
        {
            return ApplyPendingDacCodes(
                registerContext, PRODUCT_MODBUS_DAC_APPLY_KEY_VALUE);
        }
        return MODBUS_EXCEPTION_NONE;
    }

    if (IsDigitalOutputRangeValid(starting_address, quantity))
    {
        product_modbus_register_context_t stagedContext = *registerContext;
        bool applyRequested = false;
        uint16_t index;

        for (index = 0U; index < quantity; index++)
        {
            uint16_t address = (uint16_t)(starting_address + index);
            ModbusExceptionCode_t result;

            if (address < PRODUCT_MODBUS_DO_APPLY_KEY_ADDRESS)
            {
                result = StageDigitalOutput(
                    &stagedContext, address, values[index]);
                if (result != MODBUS_EXCEPTION_NONE)
                {
                    return result;
                }
            }
            else if ((address == PRODUCT_MODBUS_DO_APPLY_KEY_ADDRESS) &&
                     (index == (uint16_t)(quantity - 1U)) &&
                     (values[index] == PRODUCT_MODBUS_DO_APPLY_KEY_VALUE))
            {
                applyRequested = true;
            }
            else
            {
                return (address <= PRODUCT_MODBUS_DO_APPLY_KEY_ADDRESS) ?
                    MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE :
                    MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
            }
        }

        registerContext->pendingDigitalOutputMask =
            stagedContext.pendingDigitalOutputMask;
        registerContext->digitalOutputPendingMask =
            stagedContext.digitalOutputPendingMask;
        if (applyRequested)
        {
            return ApplyPendingDigitalOutputs(
                registerContext, PRODUCT_MODBUS_DO_APPLY_KEY_VALUE);
        }
        return MODBUS_EXCEPTION_NONE;
    }

    if ((starting_address == PRODUCT_MODBUS_FACTORY_CAL_UNLOCK1_ADDRESS) &&
        (quantity == 2U))
    {
        FactoryCalibrationService_SetUnlockKey1(values[0]);
        FactoryCalibrationService_SetUnlockKey2(values[1]);
        return MODBUS_EXCEPTION_NONE;
    }

    if ((starting_address == PRODUCT_MODBUS_FACTORY_FRAM_COMMAND_ADDRESS) &&
        (quantity == 1U))
    {
        return ExecuteFactoryFramCommand(values[0]);
    }

    if ((starting_address == PRODUCT_MODBUS_DIAGNOSTICS_RESET_CODE_ADDRESS) &&
        (quantity == 2U))
    {
        FaultCode_t code = (FaultCode_t)values[0];
        uint32_t safety_source_mask = 0U;
        SystemFaultResetResult_t reset_result;

        registerContext->diagnosticResetLastCode = values[0];
        registerContext->diagnosticResetTimestampMs =
            registerContext->systemTimestampMs;
        if (values[1] != PRODUCT_DIAGNOSTICS_CLEAR_KEY_VALUE)
        {
            registerContext->diagnosticResetResult =
                PRODUCT_DIAGNOSTICS_RESET_RESULT_INVALID_KEY;
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        if (code == FAULT_CODE_MCU_OVERTEMPERATURE)
        {
            safety_source_mask = SAFETY_SOURCE_MCU_OVERTEMPERATURE;
        }
        else if (code == FAULT_CODE_LOW_VOLTAGE)
        {
            safety_source_mask = SAFETY_SOURCE_LOW_VOLTAGE;
        }

        reset_result = SystemFaultService_Reset(
            code, safety_source_mask, registerContext->systemTimestampMs, 0U);
        switch (reset_result)
        {
            case SYSTEM_FAULT_RESET_OK:
                registerContext->diagnosticResetResult =
                    PRODUCT_DIAGNOSTICS_RESET_RESULT_SUCCESS;
                break;
            case SYSTEM_FAULT_RESET_NOT_ACTIVE:
                registerContext->diagnosticResetResult =
                    PRODUCT_DIAGNOSTICS_RESET_RESULT_NOT_ACTIVE;
                return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
            case SYSTEM_FAULT_RESET_CONDITION_ACTIVE:
                registerContext->diagnosticResetResult =
                    PRODUCT_DIAGNOSTICS_RESET_RESULT_CONDITION_ACTIVE;
                return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
            case SYSTEM_FAULT_RESET_INVALID_ARGUMENT:
                registerContext->diagnosticResetResult =
                    PRODUCT_DIAGNOSTICS_RESET_RESULT_INVALID_CODE;
                return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
            default:
                registerContext->diagnosticResetResult =
                    PRODUCT_DIAGNOSTICS_RESET_RESULT_FAILED;
                return MODBUS_EXCEPTION_SERVER_DEVICE_FAILURE;
        }
        if (registerContext->diagnosticFaultIndex >=
            FaultService_GetActiveCount())
        {
            registerContext->diagnosticFaultIndex = 0U;
        }
        return MODBUS_EXCEPTION_NONE;
    }

    if ((starting_address == PRODUCT_MODBUS_DIAGNOSTICS_FAULT_INDEX_ADDRESS) &&
        (quantity == 1U))
    {
        if (values[0] >= FaultService_GetActiveCount())
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->diagnosticFaultIndex = values[0];
        return MODBUS_EXCEPTION_NONE;
    }
    if ((starting_address == PRODUCT_MODBUS_SYSTEM_EVENT_INDEX_ADDRESS) &&
        (quantity == 1U))
    {
        if (values[0] >= SystemEventService_GetCount())
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->systemEventIndex = values[0];
        return MODBUS_EXCEPTION_NONE;
    }
    if ((starting_address == PRODUCT_MODBUS_SNAPSHOT_INDEX_ADDRESS) &&
        (quantity == 1U))
    {
        if (values[0] >= SnapshotService_GetCount())
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        registerContext->snapshotIndex = values[0];
        return MODBUS_EXCEPTION_NONE;
    }

    if (!ResolveTemperatureRegisterRange(starting_address, quantity,
                                         &temperatureChannel,
                                         &temperatureOffset))
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }
    pendingConfig = registerContext->pendingConfig[temperatureChannel];

    if ((temperatureOffset == 3U) && (quantity == 2U))
    {
        filterTimeConstant = RegistersToFloat(values[0], values[1]);
        if (!IsFilterTimeConstantValid(filterTimeConstant))
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        pendingConfig.filterTimeConstantSeconds = filterTimeConstant;
    }
    else if ((temperatureOffset == 7U) && (quantity == 1U))
    {
        if (!IsSensorTypeValid(values[0]))
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        pendingConfig.sensorType = values[0];
    }
    else if (((temperatureOffset == 7U) && (quantity == 3U)) ||
             ((temperatureOffset == 8U) && (quantity == 2U)))
    {
        ModbusExceptionCode_t applyResult;
        uint16_t cjcSource = (temperatureOffset == 7U) ? values[1] : values[0];
        uint16_t applyKey = (temperatureOffset == 7U) ? values[2] : values[1];
        if (((temperatureOffset == 7U) && !IsSensorTypeValid(values[0])) ||
            (cjcSource > EVENT_CJC_SOURCE_EXTERNAL_2))
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        if (temperatureOffset == 7U) pendingConfig.sensorType = values[0];
        pendingConfig.cjcSource = cjcSource;
        registerContext->pendingConfig[temperatureChannel] = pendingConfig;
        registerContext->pendingDirty[temperatureChannel] = true;
        applyResult = ApplyPendingConfiguration(
            registerContext, temperatureChannel, applyKey);
        return applyResult;
    }
    else if ((temperatureOffset == 8U) && (quantity == 1U))
    {
        if (values[0] > EVENT_CJC_SOURCE_EXTERNAL_2)
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        pendingConfig.cjcSource = values[0];
    }
    else if ((temperatureOffset == 9U) && (quantity == 1U))
    {
        return ApplyPendingConfiguration(registerContext, temperatureChannel,
                                         values[0]);
    }
    else if ((temperatureOffset == 10U) && (quantity == 1U))
    {
        int16_t cjcOffset = (int16_t)values[0];
        if ((cjcOffset < EVENT_CJC_OFFSET_MIN_CENTI_C) ||
            (cjcOffset > EVENT_CJC_OFFSET_MAX_CENTI_C))
        {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        pendingConfig.cjcOffsetCentiC = cjcOffset;
    }
    else
    {
        return MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
    }

    registerContext->pendingConfig[temperatureChannel] = pendingConfig;
    registerContext->pendingDirty[temperatureChannel] = true;
    return MODBUS_EXCEPTION_NONE;
}

void ProductModbusRegisterAdapter_GetInterface(
    ModbusSlaveRegisterInterface_t *interface)
{
    if (interface != NULL)
    {
        interface->read_holding_registers = ReadRegisters;
        interface->read_input_registers = ReadRegisters;
        interface->write_single_register = WriteSingleRegister;
        interface->write_multiple_registers = WriteMultipleRegisters;
        interface->context = &s_registerContext;
    }
}

void ProductModbusRegisterAdapter_SetSystemTimestamp(uint32_t timestamp_ms)
{
    s_registerContext.systemTimestampMs = timestamp_ms;
}

bool ProductModbusRegisterAdapter_SetTemperatureInputMonitor(
    const product_temperature_input_monitor_t *monitor)
{
    return ProductModbusRegisterAdapter_SetTemperatureInputMonitorForChannel(
        0U, monitor);
}

bool ProductModbusRegisterAdapter_SetTemperatureInputMonitorForChannel(
    uint8_t channel,
    const product_temperature_input_monitor_t *monitor)
{
    if ((channel >= PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) ||
        (monitor == NULL) ||
        !IsTemperatureValueValid(monitor->unfilteredProcessValue) ||
        !IsTemperatureValueValid(monitor->filteredProcessValue))
    {
        return false;
    }

    s_registerContext.monitor[channel] = *monitor;
    return true;
}

void ProductModbusRegisterAdapter_GetTemperatureInputConfig(
    product_temperature_input_config_t *config)
{
    (void)ProductModbusRegisterAdapter_GetTemperatureInputConfigForChannel(
        0U, config);
}

bool ProductModbusRegisterAdapter_GetTemperatureInputConfigForChannel(
    uint8_t channel,
    product_temperature_input_config_t *config)
{
    if ((channel >= PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) ||
        (config == NULL))
    {
        return false;
    }
    *config = s_registerContext.activeConfig[channel];
    return true;
}

uint16_t ProductModbusRegisterAdapter_GetTemperatureInputConfigurationRevision(
    void)
{
    return
        ProductModbusRegisterAdapter_GetTemperatureInputConfigurationRevisionForChannel(
            0U);
}

uint16_t
ProductModbusRegisterAdapter_GetTemperatureInputConfigurationRevisionForChannel(
    uint8_t channel)
{
    return (channel < PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) ?
        s_registerContext.configurationRevision[channel] : 0U;
}

bool ProductModbusRegisterAdapter_RestoreTemperatureInputConfig(
    const product_temperature_input_config_t *config,
    uint16_t configuration_revision)
{
    return ProductModbusRegisterAdapter_RestoreTemperatureInputConfigForChannel(
            0U, config, configuration_revision);
}

bool ProductModbusRegisterAdapter_RestoreTemperatureInputConfigForChannel(
    uint8_t channel,
    const product_temperature_input_config_t *config,
    uint16_t configuration_revision)
{
    if ((channel >= PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) ||
        (config == NULL) || (configuration_revision == 0U) ||
        !IsFilterTimeConstantValid(config->filterTimeConstantSeconds) ||
        !IsSensorTypeValid(config->sensorType) ||
        (config->cjcSource > EVENT_CJC_SOURCE_EXTERNAL_2) ||
        (config->cjcOffsetCentiC < EVENT_CJC_OFFSET_MIN_CENTI_C) ||
        (config->cjcOffsetCentiC > EVENT_CJC_OFFSET_MAX_CENTI_C))
    {
        return false;
    }
    s_registerContext.activeConfig[channel] = *config;
    s_registerContext.pendingConfig[channel] = *config;
    s_registerContext.configurationRevision[channel] =
        configuration_revision;
    s_registerContext.pendingDirty[channel] = false;
    return true;
}

bool ProductModbusRegisterAdapter_HasPendingTemperatureInputConfig(void)
{
    return
        ProductModbusRegisterAdapter_HasPendingTemperatureInputConfigForChannel(
            0U);
}

bool ProductModbusRegisterAdapter_HasPendingTemperatureInputConfigForChannel(
    uint8_t channel)
{
    return (channel < PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) &&
           s_registerContext.pendingDirty[channel];
}

void ProductModbusRegisterAdapter_GetPendingTemperatureInputConfig(
    product_temperature_input_config_t *config)
{
    (void)ProductModbusRegisterAdapter_GetPendingTemperatureInputConfigForChannel(
        0U, config);
}

bool ProductModbusRegisterAdapter_GetPendingTemperatureInputConfigForChannel(
    uint8_t channel,
    product_temperature_input_config_t *config)
{
    if ((channel >= PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT) ||
        (config == NULL))
    {
        return false;
    }
    *config = s_registerContext.pendingConfig[channel];
    return true;
}

void ProductModbusRegisterAdapter_DiscardPendingTemperatureInputConfig(void)
{
    ProductModbusRegisterAdapter_DiscardPendingTemperatureInputConfigForChannel(
        0U);
}

void ProductModbusRegisterAdapter_DiscardPendingTemperatureInputConfigForChannel(
    uint8_t channel)
{
    if (channel < PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT)
    {
        s_registerContext.pendingConfig[channel] =
            s_registerContext.activeConfig[channel];
        s_registerContext.pendingDirty[channel] = false;
    }
}

bool ProductModbusRegisterAdapter_GetPwmConfig(
    uint8_t channel,
    product_pwm_output_config_t *config)
{
    if ((channel >= PRODUCT_MODBUS_PWM_CHANNEL_COUNT) || (config == NULL))
    {
        return false;
    }
    *config = s_registerContext.activePwmConfig[channel];
    return true;
}

bool ProductModbusRegisterAdapter_GetPendingPwmConfig(
    uint8_t channel,
    product_pwm_output_config_t *config)
{
    if ((channel >= PRODUCT_MODBUS_PWM_CHANNEL_COUNT) || (config == NULL))
    {
        return false;
    }
    *config = s_registerContext.pendingPwmConfig[channel];
    return true;
}

uint16_t ProductModbusRegisterAdapter_GetPwmConfigurationRevision(void)
{
    return s_registerContext.pwmConfigurationRevision;
}

uint16_t ProductModbusRegisterAdapter_GetPwmPendingMask(void)
{
    return s_registerContext.pwmPendingMask;
}

void ProductModbusRegisterAdapter_DiscardPendingPwmConfig(void)
{
    (void)memcpy(s_registerContext.pendingPwmConfig,
                 s_registerContext.activePwmConfig,
                 sizeof(s_registerContext.pendingPwmConfig));
    s_registerContext.pwmPendingMask = 0U;
}

bool ProductModbusRegisterAdapter_GetDacCode(
    uint8_t channel,
    uint16_t *code)
{
    if ((channel >= PRODUCT_MODBUS_DAC_CHANNEL_COUNT) || (code == NULL))
    {
        return false;
    }
    *code = s_registerContext.activeDacCode[channel];
    return true;
}

bool ProductModbusRegisterAdapter_GetPendingDacCode(
    uint8_t channel,
    uint16_t *code)
{
    if ((channel >= PRODUCT_MODBUS_DAC_CHANNEL_COUNT) || (code == NULL))
    {
        return false;
    }
    *code = s_registerContext.pendingDacCode[channel];
    return true;
}

uint16_t ProductModbusRegisterAdapter_GetDacConfigurationRevision(void)
{
    return s_registerContext.dacConfigurationRevision;
}

uint16_t ProductModbusRegisterAdapter_GetDacPendingMask(void)
{
    return s_registerContext.dacPendingMask;
}

uint16_t ProductModbusRegisterAdapter_GetDacStatus(void)
{
    return s_registerContext.dacStatus;
}

uint16_t ProductModbusRegisterAdapter_GetDacFailedChannel(void)
{
    return s_registerContext.dacFailedChannel;
}

void ProductModbusRegisterAdapter_DiscardPendingDacCodes(void)
{
    (void)memcpy(s_registerContext.pendingDacCode,
                 s_registerContext.activeDacCode,
                 sizeof(s_registerContext.pendingDacCode));
    s_registerContext.dacPendingMask = 0U;
}

void ProductModbusRegisterAdapter_SetLowVoltageMonitor(
    const product_low_voltage_monitor_t *monitor)
{
    if (monitor != NULL)
    {
        s_registerContext.lowVoltageMonitor = *monitor;
    }
}


void ProductModbusRegisterAdapter_NotifyDigitalInputSample(void)
{
    s_registerContext.dtxDiWritten = false;
}
