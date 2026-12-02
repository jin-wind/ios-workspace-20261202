/* Actual transaction core AND actual IOKit adapter, with MMIO/OSObject mocks.
 * The device instructions in the adapter only call zdRead/zdWrite below: no
 * device, phone, IOService IPC or physical mapping is used on HOST. */
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "ziyi_backlight_logic.h"

struct Hardware {
    uint32_t regs[256] = {};
    std::vector<std::pair<uint32_t,uint32_t>> writes;
    uint64_t us = 0, triggered_at = 0;
    unsigned trigger_count = 0, reads = 0, maps = 0;
    bool complete = true, active = false, stuck_busy = false, stale = false;
    bool tx_error = false, restore_bad = false, clock_off = false;
    unsigned board = 1;
    uint32_t mdp_busy_us = 0;
    Hardware() {
        regs[ZBL_CTRL/4] = 0x1f5;
        regs[ZBL_TRIG_CTRL/4] = 0x104; // real unrelated bit 8 preserved
        regs[ZBL_DMA_CTRL/4] = 0x14000001;
        regs[ZBL_DMA_LEN/4] = 24;
        regs[ZBL_INT/4] = (1u<<8)|(1u<<16)|(1u<<9)|(1u<<25);
    }
    uint32_t read(uint32_t reg) {
        assert(reg<0x400 && reg%4==0); ++reads;
        if (active && complete && us-triggered_at>=30) {
            regs[ZBL_INT/4] |= 1;
            if (!stuck_busy) regs[ZBL_STATUS/4] &= ~2u;
            if (tx_error) regs[ZBL_FIFO/4] |= 1u<<10;
        }
        uint32_t v = regs[reg/4];
        if (reg == ZBL_STATUS && us<mdp_busy_us) v |= 4;
        return v;
    }
    void write(uint32_t reg, uint32_t val) {
        assert(reg==ZBL_INT || reg==ZBL_TPG || reg==ZBL_FIFO_DATA || reg==ZBL_DMA_CTRL ||
            reg==ZBL_DMA_LEN || reg==ZBL_TRIGGER || reg==ZBL_FIFO_RESET);
        writes.emplace_back(reg,val);
        if (reg==ZBL_INT) {
            assert((val & ZBL_W1C_STATUS)==1u); // never ACK another owner's status
            uint32_t old=regs[reg/4];
            regs[reg/4]=(val & ~ZBL_W1C_STATUS) | ((old & ZBL_W1C_STATUS) & ~(val & ZBL_W1C_STATUS));
            if (stale) regs[reg/4] |= 1u;
        } else if (reg==ZBL_TRIGGER) {
            assert(val==1); ++trigger_count; active=true; triggered_at=us; regs[ZBL_STATUS/4] |= 2;
            if (!complete && !stuck_busy) regs[ZBL_STATUS/4] &= ~2u;
        } else if (reg==ZBL_FIFO_RESET && val==1) {
            assert(!(regs[ZBL_STATUS/4]&2)); active=false; regs[reg/4]=val;
        } else if (reg==ZBL_DMA_CTRL && restore_bad && trigger_count && !(val & (1u<<28))) {
            regs[reg/4]=~val;
        } else regs[reg/4]=val;
    }
} hw;
static unsigned checks;
#define CHECK(x) do { ++checks; if(!(x)){ std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
static struct zbl_io core_io() {
    return {&hw, [](void *p,uint32_t r){return ((Hardware*)p)->read(r);},
        [](void *p,uint32_t r,uint32_t v){((Hardware*)p)->write(r,v);},
        [](void *p,uint32_t n){((Hardware*)p)->us+=n;},
        [](void *p){return ((Hardware*)p)->us;}};
}

using vm_offset_t=uintptr_t;
using IOReturn=int;
enum { kIOReturnSuccess, kIOReturnBadArgument, kIOReturnUnsupported, kIOReturnNoMemory,
    kIOReturnBusy, kIOReturnNotReady, kIOReturnTimeout, kIOReturnIOError };
struct OSObject {
    unsigned refs=1;
    virtual ~OSObject()=default;
    virtual void free() {}
    void retain(){++refs;}
    void release(){if(--refs==0){free();delete this;}}
};
struct OSNumber:OSObject {
    uint64_t value;
    explicit OSNumber(uint64_t v):value(v){}
    uint64_t unsigned64BitValue(){return value;}
    static OSNumber *withNumber(uint64_t v,unsigned){return new OSNumber(v);}
};
struct OSBoolean:OSObject { bool value; explicit OSBoolean(bool b):value(b){} };
static OSBoolean yes(true),no(false);
static OSBoolean *kOSBooleanTrue=&yes,*kOSBooleanFalse=&no;
struct OSString:OSObject { std::string value; explicit OSString(const char *s):value(s){} };
struct OSDictionary:OSObject {
    std::map<std::string,OSObject*> objects;
    static OSDictionary *withCapacity(unsigned){return new OSDictionary;}
    ~OSDictionary(){for(auto &p:objects)p.second->release();}
    OSObject *getObject(const char *k){auto p=objects.find(k);return p==objects.end()?nullptr:p->second;}
    bool setObject(const char *k,OSObject *v){if(!v)return false;v->retain();auto old=getObject(k);objects[k]=v;if(old)old->release();return true;}
};
struct IOService:OSObject {
    OSDictionary props;
    virtual bool start(IOService*){return true;}
    virtual IOReturn setProperties(OSObject*){return kIOReturnUnsupported;}
    bool init(){return true;} bool attach(IOService*){return true;} void detach(IOService*){}
    bool setProperty(const char *k,OSObject *v){return props.setObject(k,v);}
    bool setProperty(const char *k,uint64_t v,unsigned b){auto n=OSNumber::withNumber(v,b);bool ok=setProperty(k,n);n->release();return ok;}
    bool setProperty(const char *k,const char *v){auto n=new OSString(v);bool ok=setProperty(k,n);n->release();return ok;}
    OSObject *getProperty(const char *k){return props.getObject(k);}
    void setName(const char*){} void registerService(){}
};
struct IOLock { bool locked=false; };
static IOLock *IOLockAlloc(){return new IOLock;}
static void IOLockFree(IOLock *p){assert(!p->locked);delete p;}
static void IOLockLock(IOLock *p){assert(!p->locked);p->locked=true;}
static void IOLockUnlock(IOLock *p){assert(p->locked);p->locked=false;}
#define OSDeclareDefaultStructors(name) public: name():fBrightnessLock(nullptr),fGcc(0),fDispcc(0),fDsi(0),fBrightness{},fLogs(0){} private:
#define OSDefineMetaClassAndStructors(a,b)
#define APPLE_KEXT_OVERRIDE override
#define OSDynamicCast(type,p) dynamic_cast<type*>(p)
#define OSSafeReleaseNULL(p) do{if(p){(p)->release();(p)=nullptr;}}while(0)
#define OSTypeAlloc(type) new type
#define TUNABLE(type,name,arg,value) type name=value
static struct { uint32_t v_width=1080,v_height=2400,v_depth=32; } vinfo;
static bool PE_parse_boot_argn(const char *s,void *v,unsigned n){assert(!strcmp(s,"ziyi")&&n==4);memcpy(v,&hw.board,4);return true;}
static void IOLog(const char*,...){}
static void IODelay(uint32_t n){hw.us+=n;}
static uint64_t mach_absolute_time(){return hw.us;}
static uint64_t micros(uint64_t v){return v;}
#define ZD_CBCR_OFF 0x80000000u
#define ZD_GDSC_PWR_ON 0x80000000u
#define ZD_DISPCC_PAGE 0x0af08000u
#define ZD_DISPCC_AHB 0x0a4u
#define ZD_DISPCC_BYTE0 0x028u
#define ZD_DISPCC_PCLK0 0x004u
static vm_offset_t zdMap(uint64_t pa,unsigned n){assert(n==0x4000 && !(pa&0x3fff));++hw.maps;return (vm_offset_t)pa;}
static uint32_t zdRead(vm_offset_t a){
    if(a>=0x0ae94000 && a<0x0ae94400)return hw.read((uint32_t)(a-0x0ae94000));
    if(a==0x00137004)return hw.clock_off?ZD_CBCR_OFF:1;
    if(a==0x0af09000)return ZD_GDSC_PWR_ON;
    assert(a==0x0af080a4||a==0x0af08028||a==0x0af08004);return 1;
}
static void zdWrite(vm_offset_t a,uint32_t v){assert(a>=0x0ae94000&&a<0x0ae94400);hw.write((uint32_t)(a-0x0ae94000),v);}
#include "ZiyiBacklight.inc"

static uint64_t num(OSObject *o){auto n=dynamic_cast<OSNumber*>(o);assert(n);return n->value;}
static uint64_t value(AppleARMBacklight *s){return num(dynamic_cast<OSDictionary*>(dynamic_cast<OSDictionary*>(s->getProperty("IODisplayParameters"))->getObject("brightness"))->getObject("value"));}
static bool known(AppleARMBacklight *s){return s->getProperty("ZiyiBacklightAppliedKnown")==kOSBooleanTrue;}
static IOReturn put(AppleARMBacklight *s,uint64_t v,int shape=0,const char *key="brightness") {
    auto d=new OSDictionary;auto n=new OSNumber(v);
    if(shape==2){auto rr=new OSDictionary;rr->setObject("value",n);d->setObject(key,rr);rr->release();}
    else d->setObject(key,n);
    n->release();OSDictionary *arg=d;
    if(shape==1){arg=new OSDictionary;arg->setObject("IODisplayParameters",d);d->release();}
    IOReturn r=s->setProperties(arg);arg->release();return r;
}
static void transport_tests() {
    for(uint32_t v=ZBL_MIN;v<=ZBL_MAX;++v){uint32_t w=zbl_payload(v);CHECK((w&255)==0x51&&((w>>8)&255)==(v>>8)&&((w>>16)&255)==(v&255)&&(w>>24)==255);}
    for(uint32_t v:{0u,1u,0xffffffffu,0xaaaaaaaau,0x55555555u})CHECK((zbl_ack_word(v)&ZBL_W1C_STATUS)==1u&&(zbl_ack_word(v)&~ZBL_W1C_STATUS)==(v&~ZBL_W1C_STATUS));
    for(uint64_t v:{0ull,7ull,2048ull,4095ull,65536ull,0xffffffffffffffffull}){
        hw=Hardware{};zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,v)==ZBL_RANGE);CHECK(hw.reads==0&&hw.writes.empty());}
    for(uint32_t v:{8u,256u,307u,512u,1024u,2047u}){
        hw=Hardware{};zbl_state s{};auto io=core_io();uint32_t savedirq=hw.regs[ZBL_INT/4],savedctrl=hw.regs[ZBL_DMA_CTRL/4];
        CHECK(zbl_send(&s,&io,v)==ZBL_OK);CHECK(s.applied_known&&s.applied==v&&s.completed==1&&s.restored&&!s.poisoned);
        CHECK(hw.writes[2]==std::make_pair((uint32_t)ZBL_FIFO_DATA,0xc0390003u));CHECK(hw.writes[3].second==zbl_payload(v));
        CHECK(hw.regs[ZBL_INT/4]==savedirq&&hw.regs[ZBL_DMA_CTRL/4]==savedctrl&&hw.regs[ZBL_DMA_LEN/4]==24);
    }
    for(auto p:std::vector<std::pair<uint32_t,uint32_t>>{{ZBL_CTRL,0},{ZBL_CTRL,7},{ZBL_TRIG_CTRL,0},{ZBL_TRIG_CTRL,0x10004},{ZBL_TPG,1},{ZBL_FIFO_RESET,1},{ZBL_DMA_CTRL,1u<<31}}){
        hw=Hardware{};hw.regs[p.first/4]=p.second;zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_NOT_READY);CHECK(hw.writes.empty());}
    for(auto p:std::vector<std::pair<uint32_t,uint32_t>>{{ZBL_STATUS,1u<<31},{ZBL_FIFO,1u<<10},{ZBL_ACK,1u<<16},{ZBL_PHY_ERR,1},{ZBL_TIMEOUT,16},{ZBL_CLK_STATUS,1u<<16},{ZBL_INT,1u<<24}}){
        hw=Hardware{};hw.regs[p.first/4]|=p.second;zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_PRE_ERROR);CHECK(hw.writes.empty());}
    hw=Hardware{};hw.mdp_busy_us=9000;{zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_OK);CHECK(hw.us>=9000&&hw.us<15000);}
    hw=Hardware{};hw.regs[ZBL_STATUS/4]=6;{zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_BUSY);CHECK(hw.us==200000&&hw.writes.empty());}
    hw=Hardware{};hw.stale=true;{zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_STALE_DONE);CHECK(s.poisoned&&hw.trigger_count==0);}
    for(bool busy:{false,true}){
        hw=Hardware{};hw.complete=false;hw.stuck_busy=busy;zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_TIMEOUT_ERROR);
        CHECK(s.poisoned&&!s.applied_known&&s.restored==!busy&&hw.us<=5001);auto count=hw.writes.size();CHECK(zbl_send(&s,&io,512)==ZBL_POISONED&&hw.writes.size()==count);
        if(busy)CHECK(hw.writes.back().first==ZBL_TRIGGER); // no reset/restore while DMA outstanding
    }
    hw=Hardware{};hw.tx_error=true;{zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_TX_ERROR);CHECK(s.poisoned&&!s.applied_known&&s.restored);}
    hw=Hardware{};hw.restore_bad=true;hw.regs[ZBL_DMA_CTRL/4]=0x04000001;{zbl_state s{};auto io=core_io();CHECK(zbl_send(&s,&io,307)==ZBL_RESTORE_ERROR);CHECK(s.poisoned&&!s.applied_known);}
}
static void adapter_tests() {
    IOService parent;
    hw=Hardware{};gZiyiBrightness=0;ziyiPublishBacklight(&parent);CHECK(hw.maps==0&&hw.writes.empty());
    auto s=new AppleARMBacklight;CHECK(!s->start(&parent));s->release();
    gZiyiBrightness=1;hw.board=0;s=new AppleARMBacklight;CHECK(!s->start(&parent));s->release();
    hw=Hardware{};vinfo.v_width=999;s=new AppleARMBacklight;CHECK(!s->start(&parent));s->release();vinfo.v_width=1080;
    s=new AppleARMBacklight;CHECK(s->start(&parent));CHECK(hw.maps==0&&hw.writes.empty()&&value(s)==307&&!known(s));
    CHECK(s->setProperties(nullptr)==kIOReturnBadArgument);
    auto n=new OSNumber(42);CHECK(s->setProperties(n)==kIOReturnBadArgument);n->release();
    auto d=new OSDictionary;d->setObject("brightness",kOSBooleanTrue);CHECK(s->setProperties(d)==kIOReturnBadArgument);d->release();
    d=new OSDictionary;d->setObject("IODisplayParameters",kOSBooleanTrue);CHECK(s->setProperties(d)==kIOReturnBadArgument);d->release();
    for(uint64_t v:{0ull,7ull,2048ull,65536ull,0xffffffffffffffffull})CHECK(put(s,v)==kIOReturnBadArgument);
    CHECK(put(s,307,0,"brightness-nits")==kIOReturnUnsupported);CHECK(hw.writes.empty()&&hw.maps==0);
    hw.clock_off=true;CHECK(put(s,512)==kIOReturnNotReady);CHECK(hw.writes.empty()&&hw.reads==0&&!known(s)&&value(s)==307);
    hw.clock_off=false;CHECK(put(s,512)==kIOReturnSuccess);CHECK(known(s)&&value(s)==512);
    auto count=hw.writes.size();CHECK(put(s,512)==kIOReturnSuccess&&hw.writes.size()==count);
    CHECK(put(s,256,1)==kIOReturnSuccess&&value(s)==256);CHECK(put(s,768,2)==kIOReturnSuccess&&value(s)==768);
    hw.complete=false;CHECK(put(s,1024)==kIOReturnTimeout);CHECK(value(s)==768&&known(s));
    CHECK(s->getProperty("ZiyiBacklightPoisoned")==kOSBooleanTrue);count=hw.writes.size();
    CHECK(put(s,512)==kIOReturnIOError&&hw.writes.size()==count);s->release();
}
int main(){transport_tests();adapter_tests();std::printf("PASS %u assertions: actual transport + actual IOKit adapter; simulated MMIO, no native claim\n",checks);}
