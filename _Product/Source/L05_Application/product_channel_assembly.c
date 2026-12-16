#include "product_channel_assembly.h"
#include <stddef.h>
#include <string.h>
static bool ZeroPwm(ProductChannelAssembly *a)
{
    unsigned i; bool ok=true;
    for(i=0;i<2;++i) {
        a->pwm_command[i]=0;
        if(a->configured && a->config.pwm[i]!=PRODUCT_ASSEMBLY_UNBOUND &&
           !a->io.pwm(a->io.context,a->config.pwm[i],0)) ok=false;
    }
    return ok;
}
static bool ZeroAll(ProductChannelAssembly *a)
{
    bool ok=ZeroPwm(a);
    a->do_command=false;
    if(a->configured && a->config.digital_output!=PRODUCT_ASSEMBLY_UNBOUND &&
       !a->io.digital(a->io.context,a->config.digital_output,false)) ok=false;
    return ok;
}
void ProductChannelAssembly_Init(ProductChannelAssembly *a)
{ if(a) memset(a,0,sizeof(*a)); }
bool ProductChannelAssembly_SetIo(ProductChannelAssembly *a,const ProductChannelAssemblyIo *io)
{
    if(!a || !io || a->configured || !io->pwm || !io->digital || !io->reserve || !io->inhibited) return false;
    a->io=*io; return true;
}
bool ProductChannelAssembly_Configure(ProductChannelAssembly *a,const ProductChannelAssemblyConfig *c)
{
    unsigned i; uint16_t pm=0,dm=0;
    if(!a || !c || a->run || !a->io.reserve) return false;
    for(i=0;i<2;++i) {
        if(c->low[i]>c->high[i] || c->high[i]>1000) return false;
        if(c->pwm[i]==PRODUCT_ASSEMBLY_UNBOUND) continue;
        if(c->pwm[i]>=4 || (pm&(1U<<c->pwm[i]))) return false;
        pm|=(uint16_t)(1U<<c->pwm[i]);
    }
    if(c->digital_output!=PRODUCT_ASSEMBLY_UNBOUND) {
        if(c->digital_output>=16) return false;
        dm=(uint16_t)(1U<<c->digital_output);
    }
    /* Clear old routes BEFORE releasing/replacing their ownership. */
    if(!ZeroAll(a)) {a->io_fault=true; a->state=PRODUCT_ASSEMBLY_OUTPUT_ERROR;return false;}
    if(!a->io.reserve(a->io.context,pm,dm)) return false;
    a->config=*c; a->configured=true; a->run=false; a->configuration_review=false;
    a->io_fault=!ZeroAll(a);
    a->state=a->io_fault?PRODUCT_ASSEMBLY_OUTPUT_ERROR:PRODUCT_ASSEMBLY_STOPPED;
    return !a->io_fault;
}
bool ProductChannelAssembly_SetRun(ProductChannelAssembly *a,bool run)
{
    if(!a || !a->configured || (run && (a->io_fault || a->configuration_review))) return false;
    if(!run && !ZeroPwm(a)) {a->run=false;a->io_fault=true;a->state=PRODUCT_ASSEMBLY_OUTPUT_ERROR;return false;}
    a->run=run; a->state=run?PRODUCT_ASSEMBLY_RUNNING:PRODUCT_ASSEMBLY_STOPPED; return true;
}
bool ProductChannelAssembly_Invalidate(ProductChannelAssembly *a,ProductChannelAssemblyState reason)
{
    bool ok;
    if(!a) return false;
    a->run=false; if(reason==PRODUCT_ASSEMBLY_CONFIGURATION_CHANGED) a->configuration_review=true;
    ok=ZeroAll(a); a->io_fault|=!ok;
    a->state=a->io_fault?PRODUCT_ASSEMBLY_OUTPUT_ERROR:reason; return ok;
}
void ProductChannelAssembly_Process(ProductChannelAssembly *a,bool pv_valid,bool inhibited,
    const FbPidOutput_t *c,bool trip_valid,bool trip,bool do_valid,bool digital)
{
    unsigned i; bool ok=true, heating=false;
    if(!a || !a->configured) return;
    ++a->cycles;
    if(a->io_fault) { (void)ProductChannelAssembly_Invalidate(a,PRODUCT_ASSEMBLY_OUTPUT_ERROR); return; }
    if(a->configuration_review) { (void)ProductChannelAssembly_Invalidate(a,PRODUCT_ASSEMBLY_CONFIGURATION_CHANGED); return; }
    if(!pv_valid || inhibited) {
        (void)ProductChannelAssembly_Invalidate(a,inhibited?PRODUCT_ASSEMBLY_SAFETY_INHIBIT:PRODUCT_ASSEMBLY_PV_INVALID); return;
    }
    if(a->config.trip_enabled && !trip_valid) {
        (void)ProductChannelAssembly_Invalidate(a,PRODUCT_ASSEMBLY_PROTECTION_INVALID); return;
    }
    if(c && c->valid && c->status==FB_PID_STATUS_OK && c->mv_count>0) heating=c->mv[0]>0;
    if(a->config.trip_enabled && trip && (!a->config.trip_only_when_heating || heating)) {
        a->run=false; a->state=PRODUCT_ASSEMBLY_ALARM_TRIP;
    }
    if(a->run && (!c || !c->valid || c->status!=FB_PID_STATUS_OK || c->mv_count==0 || c->mv_count>2)) {
        a->run=false; a->state=PRODUCT_ASSEMBLY_CONTROL_INVALID;
    }
    for(i=0;i<2;++i) {
        int32_t mv=(a->run && i<c->mv_count)?c->mv[i]:0;
        if(mv<0 || mv>1000) { a->run=false; a->state=PRODUCT_ASSEMBLY_CONTROL_INVALID; break; }
    }
    for(i=0;i<2;++i) {
        int32_t mv=(a->run && i<c->mv_count)?c->mv[i]:0;
        /* Match RK range mapping; zero bypasses the positive lower limit. */
        a->pwm_command[i]=mv>0?(uint16_t)(a->config.low[i]+
            ((uint32_t)mv*(a->config.high[i]-a->config.low[i])+500U)/1000U):0;
        if(a->config.pwm[i]!=PRODUCT_ASSEMBLY_UNBOUND &&
           !a->io.pwm(a->io.context,a->config.pwm[i],a->pwm_command[i])) ok=false;
    }
    /* Alarm/Logic DO remains independent of Control Run/Stop. */
    a->do_command=do_valid && digital;
    if(a->config.digital_output!=PRODUCT_ASSEMBLY_UNBOUND &&
       !a->io.digital(a->io.context,a->config.digital_output,a->do_command)) ok=false;
    if(!ok) {a->io_fault=true;(void)ProductChannelAssembly_Invalidate(a,PRODUCT_ASSEMBLY_OUTPUT_ERROR);}
}
