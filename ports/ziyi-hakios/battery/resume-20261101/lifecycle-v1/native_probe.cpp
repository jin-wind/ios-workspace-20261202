/* Standalone diagnostic, not another provider or hardware backend.
 * Reads the actual published IORegistry objects plus coherent provider state.
 * START/STOP are explicit root-only sysctl writes in a separately gated image.
 */
#include <IOKit/IOService.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSIterator.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <sys/sysctl.h>
#include <sys/errno.h>
#include "native_probe.h"
#include "provider/hakios.battery.provider.h"
extern "C" {
#include "poll/hakios.ziyi_battery_poll.h"
SYSCTL_DECL(_kern_hakios);
}

static const char *const values[ZBL_NVALUES]={"CurrentCapacity","MaxCapacity","Voltage",
    "Amperage","InstantAmperage","Temperature","HakiosTemperatureMilliC"};
static const char *const unknown[]={"BatteryInstalled","ExternalConnected","ExternalChargeCapable",
    "IsCharging","FullyCharged","AppleRawExternalConnected","AdapterDetails","AdapterInfo",
    "AppleRawCurrentCapacity","AppleRawMaxCapacity","NominalChargeCapacity","DesignCapacity",
    "CycleCount","TimeRemaining","AvgTimeToEmpty","AvgTimeToFull","AtWarnLevel","AtCriticalLevel",
    "LegacyIOBatteryInfo"};

static bool enabled(void)
{
    uint32_t board=0,probe=0,real=0,oneshot=0;
    PE_parse_boot_argn("ziyi",&board,sizeof(board));
    PE_parse_boot_argn("ziyi_battery_probe",&probe,sizeof(probe));
    PE_parse_boot_argn("ziyi_realbattery",&real,sizeof(real));
    PE_parse_boot_argn("ziyi_fg_geni",&oneshot,sizeof(oneshot));
    return board==1 && probe==1 && real==1 && oneshot==0;
}

static void collect(struct zbl_probe *out)
{
    struct hakios_battery_sample a={},b={};
    (void)hakios_battery_get_sample(&a);
    out->now_ms=hakios_battery_now_ms();out->measured_ms=a.measured_ms;
    out->valid_mask=a.valid_mask;
    out->sample[0]=a.soc_percent;out->sample[1]=a.voltage_mv;
    out->sample[2]=a.current_ma;out->sample[3]=a.temperature_millic;
    OSDictionary *matching=IOService::serviceMatching("HakiosBattery");
    if(!matching){out->probe_error=ENOMEM;return;}
    OSIterator *it=IOService::getMatchingServices(matching);
    matching->release();
    if(it) {
        while(OSObject *object=it->getNextObject()) {
            IOService *service=OSDynamicCast(IOService,object);
            if(!service)continue;
            if(++out->service_count>8){out->probe_error=E2BIG;break;}
            if(out->service_count!=1)continue;
            out->registry_id=service->getRegistryEntryID();
            for(unsigned i=0;i<ZBL_NVALUES;i++) {
                OSObject *p=service->copyProperty(values[i]);
                if(p) {
                    OSNumber *n=OSDynamicCast(OSNumber,p);
                    if(n && n->numberOfBits()==32) {
                        uint32_t value=n->unsigned32BitValue();
                        out->values[i]=value>=0x80000000u?(int32_t)((int64_t)value-0x100000000ll):(int32_t)value;
                        out->property_mask|=1u<<i;
                    } else out->probe_error=EPROTO;
                    p->release();
                }
            }
            for(unsigned i=0;i<sizeof(unknown)/sizeof(unknown[0]);i++) {
                OSObject *p=service->copyProperty(unknown[i]);
                if(p){out->unknown_mask|=1u<<i;p->release();}
            }
        }
        it->release();
    }
    (void)hakios_battery_get_sample(&b);
    out->after_ms=b.measured_ms;
    out->stable=!memcmp(&a,&b,sizeof(a));
    (void)zbl_monitor_snapshot(&out->monitor);
}

static int native_probe SYSCTL_HANDLER_ARGS
{
    (void)oidp;(void)arg1;(void)arg2;
    if(!enabled())return ENOENT;
    struct zbl_probe out={};out.version=ZBL_VERSION;out.size=sizeof(out);
    if(req->newptr) {
        if(req->newlen!=sizeof(uint32_t))return EINVAL;
        int e=SYSCTL_IN(req,&out.action,sizeof(out.action));if(e)return e;
        if(out.action==ZBL_START) {
            hakios_ziyi_battery_monitor_init();
            struct zbl_monitor state={};(void)zbl_monitor_snapshot(&state);
            out.action_rc=state.running?0:EIO; /* scheduled is NOT a sample PASS */
        } else if(out.action==ZBL_STOP) {
            out.action_rc=hakios_ziyi_battery_monitor_stop();
        } else return EINVAL;
    }
    collect(&out);
    return SYSCTL_OUT(req,&out,sizeof(out));
}
SYSCTL_PROC(_kern_hakios, OID_AUTO, ziyi_battery_native,
    CTLTYPE_OPAQUE | CTLFLAG_RW | CTLFLAG_LOCKED,
    NULL,0,native_probe,"S,zbl_probe","Explicit standalone BQ lifecycle diagnostic, no charging/presence facts");
