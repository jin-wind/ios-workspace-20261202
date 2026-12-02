#define HAKIOS_BATTERY_HOST_TEST 1
#include "hakios.battery.cpp"
#include "ziyi_bq_provider_adapter.h"
#include <cstdio>
#include <thread>
static std::atomic<uint64_t> mock_ms{100};
static bool mock_ziyi = true;
extern "C" uint64_t hakios_battery_now_ms(void) {return mock_ms;}
extern "C" int hakios_battery_is_ziyi(void) {return mock_ziyi;}
static unsigned checks = 0;
#define CHECK(x) do {++checks; if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);abort();}}while(0)
static int64_t val(const char *key) {
    auto n = dynamic_cast<OSNumber *>(battery->getProperty(key));
    if(!n)fprintf(stderr,"missing numeric key: %s at mock_ms=%llu\n",key,(unsigned long long)mock_ms.load());
    CHECK(n);
    return n->bits == 32 ? (int32_t)n->value : (int64_t)n->value;
}
static bool missing(const char *key) {
    return !battery || (!battery->getProperty(key) && !battery->testPSProperty(key));
}
static void unknowns() {
    for(const char *k : {"BatteryInstalled","ExternalConnected","IsCharging","FullyCharged",
        "ExternalChargeCapable","AppleRawExternalConnected","AdapterDetails","AdapterInfo",
        "DesignCapacity","AppleRawCurrentCapacity","AppleRawMaxCapacity","NominalChargeCapacity",
        "CycleCount","TimeRemaining","AtWarnLevel","AtCriticalLevel"}) CHECK(missing(k));
}
static void empty() {
    for(const char *k : {"CurrentCapacity","MaxCapacity","Voltage","Amperage","InstantAmperage",
        "Temperature","HakiosTemperatureMilliC"}) CHECK(missing(k));
    unknowns();
}
static hakios_battery_sample sample(uint32_t mask = HAKIOS_BATTERY_ALL) {
    hakios_battery_sample s{};
    s.size=sizeof(s); s.version=1; s.valid_mask=mask; s.measured_ms=mock_ms;
    s.soc_percent=42; s.voltage_mv=3891; s.current_ma=-123; s.temperature_millic=-1550;
    return s;
}
static void reentrant_reader() {
    hakios_battery_sample s{};
    (void)hakios_battery_get_sample(&s); // would deadlock if notifications held lock
}
int main() {
    (void)battery_group;
    CHECK(sizeof(hakios_battery_sample) == 40);
    hakios_battery_sample out{};
    CHECK(hakios_battery_get_sample(&out)==HAKIOS_BATTERY_UNAVAILABLE);
    CHECK(out.valid_mask==0); CHECK(registrations==0);
    CHECK(hakios_battery_publish_sample(0,nullptr)==HAKIOS_BATTERY_SESSION);
    CHECK(hakios_battery_unsubscribe(0)==HAKIOS_BATTERY_SESSION);
    uint64_t token=hakios_battery_subscribe(); CHECK(token!=0);
    CHECK(hakios_battery_subscribe()==0);
    auto s=sample(); no_platform=true;
    CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_UNAVAILABLE);
    CHECK(!battery); no_platform=false;
    message_hook=reentrant_reader;
    CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(registrations==1); CHECK(val("CurrentCapacity")==42); CHECK(val("MaxCapacity")==100);
    CHECK(val("Voltage")==3891); CHECK(val("Amperage")==-123); CHECK(val("InstantAmperage")==-123);
    CHECK(val("Temperature")==-155); CHECK(val("HakiosTemperatureMilliC")==-1550); unknowns();
    CHECK(hakios_battery_get_sample(&out)==0); CHECK(out.temperature_millic==-1550);
    for (auto pair : {std::pair<int,int>{-15,-2},{-5,-1},{-4,0},{0,0},{4,0},{5,1},{15,2}})
        CHECK(hakios_battery_round(pair.first,10)==pair.second);
    CHECK(hakios_battery_round(INT32_MIN,10)==-214748365);
    CHECK(hakios_battery_round(-1550,1000)==-2);

    // Valid zero never vanishes. SOC 100 and positive current imply no state flags.
    ++mock_ms; s=sample(); s.soc_percent=0; s.voltage_mv=0; s.current_ma=0; s.temperature_millic=0;
    CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(val("CurrentCapacity")==0); CHECK(val("Voltage")==0); CHECK(val("Amperage")==0);
    CHECK(val("Temperature")==0); unknowns();
    ++mock_ms; s=sample(); s.soc_percent=100; s.current_ma=111;
    CHECK(hakios_battery_publish_sample(token,&s)==0); unknowns();

    // Missing mask bits REPLACE all prior values, both PS dictionary and registry.
    ++mock_ms; s=sample(HAKIOS_BATTERY_TEMP); s.temperature_millic=-5;
    s.current_ma=1234; s.soc_percent=INT32_MIN;
    CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(val("Temperature")==-1); CHECK(val("HakiosTemperatureMilliC")==-5);
    CHECK(missing("CurrentCapacity")); CHECK(missing("MaxCapacity")); CHECK(missing("Amperage"));
    CHECK(hakios_battery_get_sample(&out)==0); CHECK(out.current_ma==0); CHECK(out.valid_mask==8);
    auto old=s; old.measured_ms=0;
    CHECK(hakios_battery_publish_sample(token,&old)==HAKIOS_BATTERY_ORDER);
    CHECK(val("Temperature")==-1);
    CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_ORDER);
    mock_ms=s.measured_ms+HAKIOS_BATTERY_FRESH_MS;
    CHECK(hakios_battery_expire(token)==0); CHECK(val("Temperature")==-1);
    ++mock_ms; unsigned before=messages;
    CHECK(hakios_battery_expire(token)==HAKIOS_BATTERY_STALE); empty(); CHECK(messages>before);
    CHECK(hakios_battery_get_sample(&out)==HAKIOS_BATTERY_UNAVAILABLE);
    // No old dictionary value reappears on repeated updateStatus.
    battery->updateStatus(); empty();
    ++mock_ms; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(hakios_battery_invalidate(token)==0); empty();
    CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_ORDER);
    ++mock_ms; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==0);
    mock_ms=s.measured_ms+HAKIOS_BATTERY_FRESH_MS+1;
    CHECK(hakios_battery_get_sample(&out)==HAKIOS_BATTERY_UNAVAILABLE); empty();
    ++mock_ms; s=sample(); s.measured_ms=mock_ms+1;
    CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_STALE); empty();
    ++mock_ms; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==0);
    --mock_ms; CHECK(hakios_battery_expire(token)==HAKIOS_BATTERY_STALE); empty();
    mock_ms += 2; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==0);
    ++mock_ms; s=sample(); s.soc_percent=101;
    CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_ARGUMENT); empty();
    for(int field=0;field<6;++field) {
        ++mock_ms; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==0);
        ++mock_ms; s=sample();
        if(field==0)s.valid_mask=16; if(field==1)s.size=0; if(field==2)s.version=99;
        if(field==3)s.reserved=1; if(field==4)s.voltage_mv=-1; if(field==5)s.temperature_millic=-273151;
        CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_ARGUMENT); empty();
    }
    ++mock_ms; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(hakios_battery_publish_sample(token,nullptr)==HAKIOS_BATTERY_ARGUMENT); empty();
    ++mock_ms; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(hakios_battery_unsubscribe(token)==0); empty();
    ++mock_ms; s=sample(); CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_SESSION);
    uint64_t next=hakios_battery_subscribe(); CHECK(next!=0 && next!=token);
    CHECK(hakios_battery_publish_sample(next,&s)==0);
    CHECK(hakios_battery_unsubscribe(token)==HAKIOS_BATTERY_SESSION);
    CHECK(hakios_battery_invalidate(token)==HAKIOS_BATTERY_SESSION); CHECK(val("CurrentCapacity")==42);
    token=next;

    // A failed allocation invalidates, rather than keeping a stale reading.
    for(auto failure: {&fail_number,&fail_dict}) {
        ++mock_ms; s=sample(); failure->store(1);
        CHECK(hakios_battery_publish_sample(token,&s)==HAKIOS_BATTERY_UNAVAILABLE); empty();
        CHECK(hakios_battery_publish_sample(token,&s)==0);
    }
    ++mock_ms; s=sample(); s.current_ma=77; fail_registry=1;
    CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(!battery->getProperty("Amperage") || val("Amperage")==77); // no retained -123
    battery->updateStatus(); CHECK(val("Amperage")==77);
    ++mock_ms; s=sample(); s.current_ma=88; fail_iterator=1;
    CHECK(hakios_battery_publish_sample(token,&s)==0);
    CHECK(!battery->getProperty("Amperage"));
    CHECK(!battery->getProperty("CurrentCapacity"));
    battery->updateStatus(); CHECK(val("Amperage")==88);
    fail_iterator=1; CHECK(hakios_battery_invalidate(token)==0); empty();
    battery->updateStatus(); empty();

    // Exact parent adapter sign/temperature, all-or-nothing client failures.
    zfg_sample bq{}; ++mock_ms; bq.valid=1; bq.started_ms=mock_ms; bq.soc_percent=7;
    bq.voltage_mv=3711; bq.current_raw_ma=-321; bq.current_micode_ma=321;
    bq.temperature_millic=-1150; bq.temperature_micode_decic=-11;
    CHECK(hakios_battery_publish_bq(token,&bq)==0);
    CHECK(val("Amperage")==-321); CHECK(val("Temperature")==-115); CHECK(val("HakiosTemperatureMilliC")==-1150);
    bq.error=ZFG_TRANSPORT; CHECK(hakios_battery_publish_bq(token,&bq)==0); empty();
    bq.valid=0; bq.error=0; CHECK(hakios_battery_publish_bq(token,&bq)==0); empty();

    // Legacy ABI is inert on ziyi, even plausible or all-zero data.
    hakios_battery_state donor{}; donor.size=sizeof(donor); donor.percent_hundredths=10000;
    donor.present=donor.external=donor.status=1;
    HakiosBatteryReport(&donor,sizeof(donor)); empty();
    CHECK(hakios_battery_unsubscribe(token)==0);
    HakiosBatteryReport(&donor,sizeof(donor)); empty();
    mock_ziyi=false; ++mock_ms; donor.current_ua=-1500; donor.temperature_hundredths=-155;
    donor.voltage_uv=3711000; donor.design_uah=3333000;
    HakiosBatteryReport(&donor,sizeof(donor)); CHECK(val("Amperage")==-2); CHECK(val("Temperature")==-155);
    CHECK(battery->getProperty("FullyCharged")==kOSBooleanFalse); CHECK(val("DesignCapacity")==3333);
    token=hakios_battery_subscribe(); empty(); mock_ziyi=true;

    // Concurrent readers/producers with reentrant notification reads.
    message_hook=nullptr;
    std::atomic<bool> bad{false};
    std::thread writer([&] {
        for(int n=0;n<3000;++n) {
            ++mock_ms; auto q=sample(); q.soc_percent=n%101; q.voltage_mv=q.soc_percent*10;
            if(hakios_battery_publish_sample(token,&q)!=0)bad=true;
        }
    });
    std::thread reader([&] {
        for(int n=0;n<5000;++n) { hakios_battery_sample q{};
            if(hakios_battery_get_sample(&q)==0 && q.voltage_mv!=q.soc_percent*10)bad=true;
        }
    });
    std::thread expirer([&] {for(int n=0;n<3000;++n) (void)hakios_battery_expire(token);});
    writer.join(); reader.join(); expirer.join(); CHECK(!bad);
    CHECK(hakios_battery_unsubscribe(token)==0); empty(); CHECK(registrations==1);
    // Delayed completion from a stopped bus owner cannot overwrite a new lease.
    uint64_t retired=hakios_battery_subscribe();
    std::atomic<bool> ready{false}, resume{false};
    int late_result=0;
    std::thread late([&] {
        auto q=sample(); q.soc_percent=88; ready=true;
        while(!resume.load()) std::this_thread::yield();
        late_result=hakios_battery_publish_sample(retired,&q);
    });
    while(!ready.load()) std::this_thread::yield();
    CHECK(hakios_battery_unsubscribe(retired)==0);
    token=hakios_battery_subscribe(); ++mock_ms; s=sample(); s.soc_percent=9;
    CHECK(hakios_battery_publish_sample(token,&s)==0);
    resume=true; late.join();
    CHECK(late_result==HAKIOS_BATTERY_SESSION); CHECK(val("CurrentCapacity")==9);
    CHECK(hakios_battery_unsubscribe(token)==0); empty();
    // Host cleanup only: production is a built-in singleton, kept for kernel life.
    battery->release(); battery=nullptr;
    printf("PASS: %u assertions; values/partial/zeros/expiry/failure/session/rounding/OOM/reentrancy/concurrency; nativeproof=false\n",checks);
}
