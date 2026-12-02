/* Explicit owner-requested joint mode. No I/O, secrets or implicit write enable. */
#ifndef ZIYI_PERSIST_PROFILE_H
#define ZIYI_PERSIST_PROFILE_H
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
static bool ziyi_joint_literal(const char *s,const char *name,char value,bool optional)
{
    if(!s)return false;
    size_t length=0,n=strlen(name);unsigned found=0;bool good=false;
    while(length<608 && s[length])length++;
    if(length==608)return false;
    for(size_t at=0;at<length;) {
        while(at<length && (s[at]==' ' || s[at]=='\t'))at++;
        size_t end=at;while(end<length && s[end]!=' ' && s[end]!='\t')end++;
        if(end-at>=n && !memcmp(s+at,name,n) && (end-at==n || s[at+n]=='=')) {
            found++;
            good=end-at==n+2 && s[at+n]=='=' && s[at+n+1]==value;
        }
        at=end;
    }
    return (optional && found==0) || (found==1 && good);
}
static bool ziyi_joint_requested_profile1(const char *args)
{
    static const struct { const char *key;char value; } gates[]={
      {"ziyi",'1'},{"ziyi_profile",'1'},{"ziyi_ufs_root",'1'},{"var_store",'1'},
      {"ziyi_var",'1'},{"ziyi_var_write",'1'},{"ziyi_var_watch",'1'},
      {"ziyi_wifi_connect",'1'},{"ziyi_wifi_scanonly",'0'}
    };
    for(unsigned i=0;i<sizeof(gates)/sizeof(gates[0]);i++)
        if(!ziyi_joint_literal(args,gates[i].key,gates[i].value,false))return false;
    /* Current combined mode is not an ADSP/MPSS coexistence release. */
    static const char *conflicts[]={"adsp","adsp_step","mpss","mpss_step","modem","modem_step"};
    for(unsigned i=0;i<sizeof(conflicts)/sizeof(conflicts[0]);i++)
        if(!ziyi_joint_literal(args,conflicts[i],'0',true))return false;
    return true;
}
/* Explicit system+motion+audio profile2. Pure raw-token admission shared by
 * PE/WiFi/BQ/userland. No I/O, no capability-success claim, no timer fallback.
 * profile1 body above remains exact. Native qualification is MAIN-owned. */
static bool ziyi_production_literal(const char *s,const char *name,const char *value,bool optional)
{
    if(!s)return false;
    size_t length=0,n=strlen(name),v=strlen(value);unsigned found=0;bool good=false;
    while(length<608 && s[length])length++;
    if(length==608)return false;
    for(size_t at=0;at<length;) {
        while(at<length && (s[at]==' ' || s[at]=='\t'))at++;
        size_t end=at;while(end<length && s[end]!=' ' && s[end]!='\t')end++;
        if(end-at>=n && !memcmp(s+at,name,n) && (end-at==n || s[at+n]=='=')) {
            found++;good=end-at==n+1+v && s[at+n]=='=' && !memcmp(s+at+n+1,value,v);
        }
        at=end;
    }
    return (optional && found==0) || (found==1 && good);
}
static bool ziyi_production_requested(const char *args)
{
    static const struct {const char *key,*value;} required[]={
      {"ziyi","1"},{"ziyi_profile","2"},{"ziyi_ufs_root","1"},{"var_store","1"},
      {"ziyi_var","1"},{"ziyi_var_write","1"},{"ziyi_var_watch","1"},
      {"ziyi_wifi_connect","1"},{"ziyi_wifi_scanonly","0"},
      {"loader_return_after","0"},{"ziyi_realbattery","1"},
      {"gpu","1"},{"ziyi_camdev","1"},{"ziyi_cam_uw","1"},
      {"ziyi_front_live","1"},{"ziyi_front_ctrl","1"},{"ziyi_front_effective","1"},
      {"ziyi_touch","1"},{"ziyi_keys","1"},{"ziyi_tsens","2"}
    };
    for(unsigned i=0;i<sizeof(required)/sizeof(required[0]);i++)
        if(!ziyi_production_literal(args,required[i].key,required[i].value,false))return false;
    /* Missing aliases are supplied only by the reviewed PE profile2 table.
     * Explicit conflicting/duplicate/malformed tokens refuse whole P2. */
    static const struct {const char *key,*value;} optional[]={
      {"adsp","0"},{"adsp_step","10"},{"adsp_keep","1"},{"adsp_listen","1"},
      {"adsp_pause","0"},{"adsp_wait","10"},{"adsp_watch","1"},
      {"ziyi_adsp_exclusive","0"},{"ziyi_adsp_power","1"},
      {"ziyi_fastrpc","1"},{"ziyi_rpc_map","1"},{"zlive","3"},{"zssa","0"},{"zgm","0"},{"ziyi_ssc_probe","0"},
      {"ziyi_audio_prod","1"},{"ziyi_audio_prepare","1"},{"ziyi_audio_query","1"},
      {"ziyi_audio_graph","1"},{"ziyi_audio_play","1"},{"ziyi_amp_ro","3"},
      {"sound","0"},{"mic","0"},{"speaker_probe","0"},
      {"mpss","0"},{"mpss_step","0"},{"modem","0"},{"modem_step","0"},
      {"ziyi_fg_geni","0"},{"ziyi_battery_probe","0"},{"ziyi_bt_stage","0"},{"ziyi_bt_probe","0"}
    };
    for(unsigned i=0;i<sizeof(optional)/sizeof(optional[0]);i++)
        if(!ziyi_production_literal(args,optional[i].key,optional[i].value,true))return false;
    /* Intentional new capabilities, not a P1 default change. Explicit0 may
     * keep an unqualified optional endpoint off in a later reviewed image. */
    if(!ziyi_production_literal(args,"ziyi_haptic","5",true) && !ziyi_production_literal(args,"ziyi_haptic","0",false))return false;
    if(!ziyi_production_literal(args,"ziyi_bl","1",true) && !ziyi_production_literal(args,"ziyi_bl","0",false))return false;
    return true;
}
static bool ziyi_joint_requested(const char *args)
{
    return ziyi_joint_requested_profile1(args) || ziyi_production_requested(args);
}
#endif
