#include "product_fb_schedule_integration.h"
#include "product_sensor_measurement_service.h"
#include "product_temperature_input_types.h"
#include "DigitalInputService.h"
#include <assert.h>
#include <stdio.h>
static ProductSensorMeasurementSnapshot_t sample;
static uint16_t pwm[4],pmask,dmask;
static bool digital,inhibit,fail_pwm;
static uint32_t now;
bool ProductSensorMeasurementService_GetSnapshot(uint8_t ch,ProductSensorMeasurementSnapshot_t *out)
{if(ch || !out)return false;*out=sample;return true;}
bool DigitalInputService_GetSnapshot(DigitalInputSnapshot_t *out) {(void)out;return false;}
static bool Wp(void *ctx,uint8_t ch,uint16_t duty)
{(void)ctx;pwm[ch]=duty;return !(fail_pwm && ch==1);}
static bool Wd(void *ctx,uint8_t ch,bool active) {(void)ctx;(void)ch;digital=active;return true;}
static bool Reserve(void *ctx,uint16_t pm,uint16_t dm) {(void)ctx;pmask=pm;dmask=dm;return true;}
static bool Inhibit(void *ctx) {(void)ctx;return inhibit;}
static void Scan(void)
{ now+=20;sample.processed_timestamp_ms=now;++sample.sample_sequence;ProductFbScheduleIntegration_Process(now); }
static ProductChannelAssembly State(void)
{ProductChannelAssembly a;assert(ProductFbScheduleIntegration_GetCh0Assembly(&a));return a;}
static ProductCh0PidTestDiagnostics Pid(void)
{ProductCh0PidTestDiagnostics d;assert(ProductFbScheduleIntegration_GetCh0PidTest(&d));return d;}
static void TestOutputPolicyBounds(void)
{
 ProductChannelAssembly a;ProductChannelAssemblyConfig c={0};
 ProductChannelAssemblyIo io={Wp,Wd,Reserve,Inhibit,NULL};
 FbPidOutput_t out={{1000,500},2,true,false,FB_PID_STATUS_OK,0};
 ProductChannelAssembly_Init(&a);assert(ProductChannelAssembly_SetIo(&a,&io));
 c.pwm[0]=0;c.pwm[1]=1;c.low[0]=100;c.high[0]=900;c.high[1]=1000;c.digital_output=0;
 assert(ProductChannelAssembly_Configure(&a,&c));assert(ProductChannelAssembly_SetRun(&a,true));
 ProductChannelAssembly_Process(&a,true,false,&out,true,false,true,true);
 assert(pwm[0]==900 && pwm[1]==500 && digital);
 out.mv[0]=1;out.mv[1]=0;ProductChannelAssembly_Process(&a,true,false,&out,true,false,true,false);
 assert(pwm[0]==101 && pwm[1]==0);
 out.mv[0]=0;ProductChannelAssembly_Process(&a,true,false,&out,true,false,true,true);
 assert(pwm[0]==0 && digital); /* no minimum-duty forcing when MV=0 */
 out.mv[0]=500;out.mv[1]=1001;ProductChannelAssembly_Process(&a,true,false,&out,true,false,true,true);
 assert(!a.run && pwm[0]==0 && pwm[1]==0 && digital);
 assert(ProductChannelAssembly_SetRun(&a,true));out.mv[1]=0;out.mv[0]=-1;
 ProductChannelAssembly_Process(&a,true,false,&out,true,false,true,true);assert(!a.run && pwm[0]==0);
 assert(ProductChannelAssembly_SetRun(&a,true));out.mv[0]=500;
 ProductChannelAssembly_Process(&a,true,false,NULL,true,false,true,true);assert(!a.run && pwm[0]==0 && digital);
 c.trip_enabled=true;assert(ProductChannelAssembly_Configure(&a,&c));assert(ProductChannelAssembly_SetRun(&a,true));
 ProductChannelAssembly_Process(&a,true,false,&out,false,false,true,true);
 assert(!a.run && a.state==PRODUCT_ASSEMBLY_PROTECTION_INVALID && !digital);
 assert(ProductChannelAssembly_SetRun(&a,true));out.valid=false;
 ProductChannelAssembly_Process(&a,true,false,&out,true,false,true,true);
 assert(!a.run && pwm[0]==0 && digital);
}

int main(void)
{
 ProductPidControllerAdapter_t external={0};
 const ProductPidControllerAdapterConfig_t pc={FB_PID_MODE_PID,FB_PID_MODE_PID,FB_PID_ACTION_HEAT,200,100,0};
 ProductChannelAssemblyConfig c={0};ProductChannelAssembly a;FbAlarmConfig_t ac;
 FbLogicConfig_t lc;FbMovingAverageOutput ma;ProductAlarmLogicAdapter_t *al;
 ProductAlSource_t src[4]={{PRODUCT_AL_SOURCE_ALARM,0,0},{PRODUCT_AL_SOURCE_ONE,0,0},
   {PRODUCT_AL_SOURCE_ONE,0,0},{PRODUCT_AL_SOURCE_ONE,0,0}};
 ProductChannelAssemblyIo io={Wp,Wd,Reserve,Inhibit,NULL};
 TestOutputPolicyBounds();
 assert(ProductFbScheduleIntegration_Init(0));
 assert(!State().configured && !State().run);
 sample.valid=true;sample.input_error=61;sample.processed_timestamp_valid=true;
 sample.configuration_range_valid=true;sample.configuration_minimum=-200000;sample.configuration_maximum=1300000;
 sample.sensor_type=PRODUCT_SENSOR_TYPE_TC_K;sample.configuration_revision=1;sample.engineering_value=25000;
 Scan(); assert(ProductFbScheduleIntegration_GetCh0MovingAverage(&ma));assert(ma.sample_count==0);
 assert(ProductFbScheduleIntegration_SetCh0AssemblyIo(&io));
 al=ProductFbScheduleIntegration_GetAlarmLogicAdapter();
 FbAlarm_DefaultConfig(&ac);ac.mode=FB_ALARM_MODE_ABSOLUTE_HIGH;ac.alarm_high=30000;
 assert(ProductAlarmLogicAdapter_SetAlarm(al,0,0,&ac,true));
 FbLogic_DefaultConfig(&lc);lc.operator_type=FB_LOGIC_OPERATOR_AND;
 assert(ProductAlarmLogicAdapter_SetLogic(al,0,&lc,src,true));
 assert(ProductFbScheduleIntegration_ConfigureCh0PidTest(false,40000,500));
 c.pwm[0]=0;c.pwm[1]=1;c.low[0]=100;c.high[0]=900;c.high[1]=1000;
 c.digital_output=0;c.do_source=(ProductAlSource_t){PRODUCT_AL_SOURCE_LOGIC,0,0};
 c.trip_source=c.do_source;c.trip_enabled=true;c.trip_only_when_heating=true;
 assert(ProductFbScheduleIntegration_ConfigureCh0Assembly(&c));assert(pmask==3 && dmask==1);
 assert(!State().run && pwm[0]==0 && !digital);
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();
 assert(pwm[0]==500 && pwm[1]==0 && !digital && Pid().input.enable);
 assert(Pid().input.pv==25000 && Pid().input.sv==40000);
 /* Alarm is independent; this scan computes MV then policy consumes fresh Logic. */
 sample.engineering_value=35000;Scan();a=State();
 assert(Pid().controller.callback_count==3 && !a.run && a.state==PRODUCT_ASSEMBLY_ALARM_TRIP);
 assert(pwm[0]==0 && digital);
 Scan();assert(digital && pwm[0]==0); /* DO continues while Control is stopped. */
 sample.engineering_value=25000;Scan();assert(!digital && !State().run);
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();assert(pwm[0]==500);
 sample.valid=false;Scan();assert(!State().run && pwm[0]==0 && !digital);
 sample.valid=true;Scan();assert(!State().run && pwm[0]==0); /* no automatic restart */
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();
 inhibit=true;++now;ProductFbScheduleIntegration_Process(now);assert(pwm[0]==0 && !State().run);
 inhibit=false;++now;ProductFbScheduleIntegration_Process(now);assert(pwm[0]==0 && !State().run);
 inhibit=true;Scan();assert(!State().run && State().state==PRODUCT_ASSEMBLY_SAFETY_INHIBIT && pwm[0]==0);
 inhibit=false;Scan();assert(!State().run);
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();
 ++sample.configuration_revision;Scan();assert(State().configuration_review && !State().run && pwm[0]==0);
 assert(!ProductFbScheduleIntegration_SetCh0Run(true));
 assert(ProductFbScheduleIntegration_ConfigureCh0Assembly(&c));
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();assert(pwm[0]==500);
 fail_pwm=true;Scan();assert(State().io_fault && !State().run && pwm[0]==0 && !digital);
 assert(!ProductFbScheduleIntegration_SetCh0Run(true));fail_pwm=false;
 assert(ProductFbScheduleIntegration_ConfigureCh0Assembly(&c));assert(!State().io_fault);
 /* Invalid route transaction does not replace ownership or config. */
 c.pwm[1]=0;assert(!ProductFbScheduleIntegration_ConfigureCh0Assembly(&c));assert(pmask==3);
 c.pwm[1]=1;c.low[0]=901;assert(!ProductFbScheduleIntegration_ConfigureCh0Assembly(&c));
 assert(ProductFbScheduleIntegration_Init(now));assert(pmask==0 && dmask==0 && pwm[0]==0);
 /* Public controller binding uses the same raw PV input, not Alarm enable. */
 Scan();assert(ProductFbScheduleIntegration_SetCh0AssemblyIo(&io));
 assert(ProductPidControllerAdapter_Init(&external,&pc,ProductFbScheduleIntegration_ReadCh0ControlInput,NULL));
 assert(FbPid_SetTestMv(&external.fb_pid,250)==FB_PID_STATUS_OK);
 assert(ProductFbScheduleIntegration_BindCh0Controller(&external));
 al=ProductFbScheduleIntegration_GetAlarmLogicAdapter();
 ac.alarm_high=20000;assert(ProductAlarmLogicAdapter_SetAlarm(al,0,0,&ac,true));
 c.low[0]=100;c.high[0]=900;c.trip_enabled=false;c.do_source=(ProductAlSource_t){PRODUCT_AL_SOURCE_ALARM,0,0};
 assert(ProductFbScheduleIntegration_ConfigureCh0Assembly(&c));
 Scan();assert(digital && !State().run); /* absolute Alarm works without configured SV */
 assert(ProductFbScheduleIntegration_SetChannelSv(0,40000)==PRODUCT_CHANNEL_SV_OK);
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();assert(pwm[0]==300 && digital);
 ++sample.quality_revision;Scan();assert(!State().run && pwm[0]==0 && digital);
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();assert(pwm[0]==300);
 assert(ProductFbScheduleIntegration_SetCh0Run(false));assert(pwm[0]==0);Scan();assert(digital);
 assert(ProductFbScheduleIntegration_SetCh0Run(true));Scan();
 now+=220;ProductFbScheduleIntegration_Process(now);assert(!State().run && pwm[0]==0);
 Scan();assert(!State().run);
 assert(ProductFbScheduleIntegration_Init(now));ProductPidControllerAdapter_Deinit(&external);
 puts("PASS: independent Control / Alarm-Logic, MV mapping, DO while stopped, PV loss, safety, config review, IO failure, no auto restart, MA disabled");
 return 0;
}
