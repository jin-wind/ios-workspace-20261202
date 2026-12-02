/* Pure userland admission; shared Peirce policy is authoritative for P2.
 * This manual caller adds timer0 and legacy-haptic-off, never kernel defaults.
 * It does not establish that the endpoint exists, is ready, or was native-tested. */
#ifndef HAPTICS_LEAF_GATE_H
#define HAPTICS_LEAF_GATE_H
#include "ziyi_persist_profile.h"
static int leaf_profile_args(const char *args) {
 if(!ziyi_joint_literal(args,"loader_return_after",'0',false)||
    !ziyi_joint_literal(args,"haptic",'0',true))return 0;
 if(ziyi_production_requested(args)) {
  /* P2 default5 is owner-specified. Explicit0 disables this caller too. */
  return ziyi_production_literal(args,"ziyi_haptic","5",true)?2:0;
 }
 /* A malformed/conflicting P2 must not fall through to the old var0 caller. */
 if(!ziyi_joint_literal(args,"ziyi_profile",'1',true))return 0;
 if(!ziyi_joint_literal(args,"ziyi",'1',false)||
    !ziyi_joint_literal(args,"ziyi_ufs_root",'1',false)||
    !ziyi_joint_literal(args,"ziyi_haptic",'5',false))return 0;
 const char *off[]={"adsp","adsp_step","mpss","mpss_step","modem","modem_step","speaker_probe","mic"};
 for(unsigned i=0;i<sizeof(off)/sizeof(off[0]);i++)if(!ziyi_joint_literal(args,off[i],'0',true))return 0;
 if(ziyi_joint_literal(args,"var_store",'1',false))return ziyi_joint_requested(args)?1:0;
 return ziyi_joint_literal(args,"var_store",'0',false)?1:0;
}
#endif
