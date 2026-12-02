#ifndef ZIYI_FOREGROUND_POLICY_H
#define ZIYI_FOREGROUND_POLICY_H
enum { FG_MATCH = 0, FG_OTHER = 3, FG_UNKNOWN = 4 };
/* Only the complete, typed system reply is evidence; running/PID alone is not. */
static inline int fg_decide(int identity_ok, int typed_state, int state,
                            int typed_flag, int flag)
{
    if (!identity_ok || !typed_state || !typed_flag || (flag != 0 && flag != 1))
        return FG_UNKNOWN;
    if (!flag) return state == 8 ? FG_UNKNOWN : FG_OTHER;
    return state == 8 ? FG_MATCH : FG_UNKNOWN;
}
#endif
