#include <assert.h>
#include <stdio.h>
#include "foreground_policy.h"
int main(void) {
    assert(fg_decide(1,1,8,1,1)==FG_MATCH);
    assert(fg_decide(1,1,4,1,0)==FG_OTHER);
    assert(fg_decide(1,1,2,1,0)==FG_OTHER);
    assert(fg_decide(0,1,8,1,1)==FG_UNKNOWN);
    assert(fg_decide(1,0,8,1,1)==FG_UNKNOWN);
    assert(fg_decide(1,1,8,0,1)==FG_UNKNOWN);
    assert(fg_decide(1,1,4,1,1)==FG_UNKNOWN);
    assert(fg_decide(1,1,8,1,0)==FG_UNKNOWN);
    assert(fg_decide(1,1,8,1,2)==FG_UNKNOWN);
    puts("PASS 9 host policy cases; no iOS execution");
}
