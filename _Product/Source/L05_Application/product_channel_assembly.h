#ifndef PRODUCT_CHANNEL_ASSEMBLY_H
#define PRODUCT_CHANNEL_ASSEMBLY_H
#include <stdbool.h>
#include <stdint.h>
#include "FbPid.h"
#include "product_alarm_logic_adapter.h"
#define PRODUCT_ASSEMBLY_UNBOUND 255U
/* Product routing only. PWM MV and limits are permille; temperature is milli-C. */
typedef struct {
    uint8_t pwm[2];
    uint16_t low[2], high[2];
    uint8_t digital_output;
    ProductAlSource_t do_source, trip_source;
    bool trip_enabled, trip_only_when_heating;
} ProductChannelAssemblyConfig;
typedef struct {
    bool (*pwm)(void *, uint8_t, uint16_t);
    bool (*digital)(void *, uint8_t, bool);
    /* Atomically replace this owner's masks. Must reject unavailable/busy IO. */
    bool (*reserve)(void *, uint16_t, uint16_t);
    bool (*inhibited)(void *);
    void *context;
} ProductChannelAssemblyIo;
typedef enum {
    PRODUCT_ASSEMBLY_STOPPED=0, PRODUCT_ASSEMBLY_RUNNING,
    PRODUCT_ASSEMBLY_PV_INVALID, PRODUCT_ASSEMBLY_CONFIGURATION_CHANGED,
    PRODUCT_ASSEMBLY_SAFETY_INHIBIT, PRODUCT_ASSEMBLY_PROTECTION_INVALID,
    PRODUCT_ASSEMBLY_ALARM_TRIP, PRODUCT_ASSEMBLY_CONTROL_INVALID,
    PRODUCT_ASSEMBLY_OUTPUT_ERROR
} ProductChannelAssemblyState;
typedef struct {
    ProductChannelAssemblyConfig config;
    ProductChannelAssemblyIo io;
    ProductChannelAssemblyState state;
    bool configured, run, io_fault, configuration_review;
    uint16_t pwm_command[2];
    bool do_command;
    uint32_t cycles;
} ProductChannelAssembly;
void ProductChannelAssembly_Init(ProductChannelAssembly *a);
bool ProductChannelAssembly_SetIo(ProductChannelAssembly *a, const ProductChannelAssemblyIo *io);
bool ProductChannelAssembly_Configure(ProductChannelAssembly *a, const ProductChannelAssemblyConfig *config);
bool ProductChannelAssembly_SetRun(ProductChannelAssembly *a, bool run);
/* A loss/change stops and requires a NEW Run request after recovery. */
bool ProductChannelAssembly_Invalidate(ProductChannelAssembly *a, ProductChannelAssemblyState reason);
void ProductChannelAssembly_Process(ProductChannelAssembly *a, bool pv_valid, bool inhibited,
    const FbPidOutput_t *control, bool trip_valid, bool trip, bool do_valid, bool digital);
#endif
