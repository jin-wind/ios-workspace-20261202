/* HOST-only: actual KERNEL logging branch + frozen-v1 return-value comparison.
 * No register writes, clock enabling, FIFO data reads, W1C or bus commands. */
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ziyi_geni.h"
#include "ziyi_geni_regs.h"

static char loader_line[512], console_line[512];
static unsigned loader_lines, console_lines;
static void loader_log_line(const char *s)
{
    assert(strlen(s)<sizeof(loader_line));
    strcpy(loader_line,s);loader_lines++;
}
static int test_printf(const char *format,...)
{
    va_list ap;va_start(ap,format);
    int n=vsnprintf(console_line,sizeof(console_line),format,ap);
    va_end(ap);assert(n>=0 && (size_t)n<sizeof(console_line));console_lines++;return n;
}
#define KERNEL 1
#define printf test_printf
#include "ziyi_geni.c"
#undef printf
#undef KERNEL

int v1_zg_init(struct zg_bus *,const struct zg_io *);
int v1_zg_survey(struct zg_bus *);

struct mock {
    uint32_t r[ZG_SPACES][ZG_MAP_SIZE/4];
    unsigned count[ZG_SPACES][ZG_MAP_SIZE/4];
    unsigned writes,commands,se_reads;
};
static uint32_t read_reg(void *p,enum zg_space space,uint32_t off)
{
    struct mock *m=p;
    assert(space<ZG_SPACES && off<ZG_MAP_SIZE && !(off&3));
    /* FIFO data and CLEAR are never read by the diagnostic. */
    if(space==ZG_SE) {
        assert(off!=S_RX && off!=S_TX && off!=S_CLEAR && off!=S_S_CLEAR);
        m->se_reads++;
    }
    m->count[space][off/4]++;
    return m->r[space][off/4];
}
static void write_reg(void *p,enum zg_space space,uint32_t off,uint32_t value)
{
    struct mock *m=p;(void)value;m->writes++;
    if(space==ZG_SE && off==S_CMD)m->commands++;
    assert(!"readonly survey attempted a hardware write");
}
static uint64_t now_us(void *p){(void)p;return 0;}
static void delay_us(void *p,uint32_t us){(void)p;(void)us;assert(!"survey must not wait");}
#define REG(m,s,o) ((m)->r[s][(o)/4])
static void fixture(struct mock *m)
{
    memset(m,0,sizeof(*m));
    /* Only these clocks/pins/fw/status were observed in native-v1.
     * FIFO/IRQ/DMA/GSI values below remain HOST synthetic fixtures. */
    REG(m,ZG_VOTE,G_VOTE)=0x443cd3c0;
    REG(m,ZG_GCC,G_M_AHB)=0;REG(m,ZG_GCC,G_S_AHB)=0x8000000a;
    REG(m,ZG_GCC,G_SE)=0x4220;REG(m,ZG_GCC,G_CMD)=0;
    REG(m,ZG_GCC,G_CFG)=1;REG(m,ZG_GCC,G_DFS)=0x21;
    REG(m,ZG_GCC,G_PERF(0))=1;
    for(unsigned i=0;i<2;i++){REG(m,ZG_GPIO,P_CFG(i))=7;REG(m,ZG_GPIO,P_IO(i))=1;}
    REG(m,ZG_SE,S_FW)=REG(m,ZG_SE,S_FW_S)=0x303;
    REG(m,ZG_SE,S_HW_TX)=0x20102864;REG(m,ZG_SE,S_HW_RX)=0x20104800;
    REG(m,ZG_SE,S_STATUS)=0;REG(m,ZG_SE,S_IOS)=7;
}
static unsigned cases;
static int compare(struct mock *m)
{
    memset(m->count,0,sizeof(m->count));m->writes=m->commands=m->se_reads=0;
    struct mock old=*m;struct zg_bus before,after;
    struct zg_io io={m,read_reg,write_reg,now_us,delay_us},oldio=io;oldio.ctx=&old;
    loader_line[0]=console_line[0]=0;loader_lines=console_lines=0;
    assert(v1_zg_init(&before,&oldio)==0 && zg_init(&after,&io)==0);
    int expected=v1_zg_survey(&before),actual=zg_survey(&after);
    assert(actual==expected && before.last_error==after.last_error);
    assert(!memcmp(&before.seen,&after.seen,sizeof(before.seen)));
    assert(!memcmp(m->r,old.r,sizeof(m->r)));
    assert(m->writes==0 && old.writes==0 && m->commands==0 && old.commands==0);
    assert(!after.opened && !after.ready && !after.poison && !after.nsave &&
           !after.pins_saved && !after.cfg_changed && !after.added_votes);
    if(after.seen.se_read) {
        const uint32_t offsets[]={S_TX_COUNT,S_RX_COUNT,S_S_IRQ,S_IRQ,S_DMA,S_GSI,S_STATUS,S_IOS};
        const char *names[]={"TXCOUNT@800","RXCOUNT@804","S_IRQ@640","M_IRQ@610",
                             "DMA@258","GSI@e18","STATUS@40","IOS@908"};
        assert(loader_lines==1 && console_lines==1 && !strcmp(loader_line,console_line));
        assert(strncmp(loader_line,"ziyi-bq-survey-v2: RAW ",22)==0);
        assert(strlen(loader_line)<320 && loader_line[strlen(loader_line)-1]=='\n');
        for(unsigned i=0;i<sizeof(offsets)/sizeof(offsets[0]);i++) {
            char value[64];snprintf(value,sizeof(value),"%s=0x%x",names[i],REG(m,ZG_SE,offsets[i]));
            const char *hit=strstr(loader_line,value);assert(hit);
            assert(hit[strlen(value)]==' ' || hit[strlen(value)]=='\n');
            assert(m->count[ZG_SE][offsets[i]/4]==1);
        }
    } else {
        assert(actual==ZG_CLOCK_OFF && m->se_reads==0 && old.se_reads==0);
        assert(loader_lines==0 && console_lines==0);
    }
    cases++;return actual;
}
int main(void)
{
    struct mock m;
    fixture(&m);assert(compare(&m)==ZG_OK);
    const uint32_t regs[]={S_TX_COUNT,S_RX_COUNT,S_S_IRQ,S_IRQ,S_DMA,S_GSI};
    for(unsigned r=0;r<sizeof(regs)/sizeof(regs[0]);r++) {
        for(unsigned bit=0;bit<32;bit++) {
            fixture(&m);REG(&m,ZG_SE,regs[r])=1u<<bit;
            compare(&m); /* v1 gates, including masks/priorities, must remain identical. */
        }
    }
    fixture(&m);REG(&m,ZG_SE,S_TX_COUNT)=1;REG(&m,ZG_SE,S_RX_COUNT)=2;
    REG(&m,ZG_SE,S_S_IRQ)=0x80000000u;assert(compare(&m)==ZG_BUSY);
    fixture(&m);REG(&m,ZG_SE,S_TX_COUNT)=REG(&m,ZG_SE,S_RX_COUNT)=0xffffffffu;
    REG(&m,ZG_SE,S_S_IRQ)=REG(&m,ZG_SE,S_IRQ)=0xffffffffu;
    REG(&m,ZG_SE,S_DMA)=REG(&m,ZG_SE,S_GSI)=0xffffffffu;
    assert(compare(&m)==ZG_MODE); /* mode still wins before FIFO/secondary BUSY */
    REG(&m,ZG_SE,S_STATUS)=ACTIVE;assert(compare(&m)==ZG_BUSY);
    const uint32_t rejection_offsets[]={S_STATUS,S_FW,S_FIFO_DISABLE,S_HW_TX,S_HW_RX};
    const uint32_t rejection_values[]={ACTIVE,0,1,0,0};
    for(unsigned i=0;i<5;i++) {
        fixture(&m);REG(&m,ZG_SE,rejection_offsets[i])=rejection_values[i];
        REG(&m,ZG_SE,S_S_IRQ)=0x12345678u;compare(&m);
    }
    for(unsigned i=0;i<4;i++) {
        fixture(&m);const uint32_t clocks[]={G_M_AHB,G_S_AHB,G_SE,G_CMD};
        REG(&m,ZG_GCC,clocks[i])=CLK_OFF;
        assert(compare(&m)==ZG_CLOCK_OFF);
    }
    fixture(&m);REG(&m,ZG_VOTE,G_VOTE)&=~(1u<<21);
    assert(compare(&m)==ZG_CLOCK_OFF); /* HWCG without its matching vote */
    printf("PASS %u readonly-v2 cases; actual KERNEL logger; frozen-v1 gates identical; zero writes/CMD/W1C; ASan/UBSan\n",cases);
    return 0;
}
