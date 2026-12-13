/* Early EL1 only, MMU off and interrupts masked. This is a one-shot
 * diagnostic. Reset after a failure, do not hand a partial setup to XNU.
 * Linked only by an explicit diagnostic build. */
#if defined(OP3T_PANEL_TEST) || defined(OP3T_GL_LINK_ONLY) || defined(OP3T_VOTES_ONLY) || defined(OP3T_CORE_ONLY) || defined(OP3T_FB_TEST) || defined(OP3T_DISPLAY_BRINGUP)
#include "pstore.h"
static void mark(unsigned stage)
{
    plog_hex("OP3T-STAGE",stage);
    __asm__ volatile("dsb sy" ::: "memory");
}
#else
static void mark(unsigned stage) { (void)stage; }
#endif

#if defined(OP3T_VOTES_ONLY) || defined(OP3T_PANEL_TEST) || defined(OP3T_CORE_ONLY) || defined(OP3T_FB_TEST) || defined(OP3T_DISPLAY_BRINGUP)
#define OP3T_VOTE_TRACE(n) mark(0x100u+(n))
#endif
#include "op3t-rpm.h"
#if !defined(OP3T_GL_LINK_ONLY) && !defined(OP3T_VOTES_ONLY)
#define OP3T_STAGE(n) mark(n)
#if defined(OP3T_CORE_ONLY)
static unsigned core_step;
#define OP3T_CORE_STEP(n) do { core_step=(n); mark(0x200u+(n)); } while (0)
#endif
#include "op3t-core.h"
#endif

static inline void barrier(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
}
static unsigned read32(unsigned a)
{
    unsigned v=*(volatile uint32_t *)(uintptr_t)a;
    barrier();
    return v;
}
static void write32(unsigned a, unsigned v)
{
    *(volatile uint32_t *)(uintptr_t)a=v;
    barrier();
}
static uint64_t counter(void)
{
    uint64_t v;
    __asm__ volatile("isb; mrs %0,cntpct_el0" : "=r"(v) :: "memory");
    return v;
}
static void delay_us(unsigned us)
{
    uint64_t freq;
    __asm__ volatile("mrs %0,cntfrq_el0" : "=r"(freq));
    uint64_t ticks=(freq*us+999999)/1000000, start=counter();
    while (counter()-start<ticks) {}
}
#if defined(OP3T_VOTES_ONLY)
int op3t_test_votes(unsigned *count)
{
    struct rpm_io io;
    io.read=read32;
    io.write=write32;
    io.delay_us=delay_us;
    mark(1);
    return op3t_rpm_votes(&io,count);
}
#elif defined(OP3T_GL_LINK_ONLY)
int op3t_test_link(void)
{
    struct rpm_io io;
    struct rpm_link link;
    io.read=read32;
    io.write=write32;
    io.delay_us=delay_us;
    mark(1);
    int rc=op3t_rpm_connect(&link,&io);
    plog_hex("LINKERR",rc);
    if(!rc) plog_hex("LINKID",link.remote);
    return rc;
}
#elif defined(OP3T_CORE_ONLY)
int op3t_test_core(struct op3t_report *report)
{
    if (!report) return -1;
    struct rpm_io io;
    io.read=read32;
    io.write=write32;
    io.delay_us=delay_us;
    report->command=0;
    report->display_status=-1;
    mark(1);
    report->rpm_status=op3t_rpm_votes(&io,&report->votes);
    if (report->rpm_status || report->votes!=6) return -1;
    struct op3t_platform p;
    p.prepare=0;
    p.rd=read32;
    p.wr=write32;
    p.us=delay_us;
    core_step=0;
    mark(2);
    report->display_status=op3t_board_core(&p);
    if (!report->display_status) {
        mark(3);
        report->command=read32(MMSS_CLAMP);
    } else {
        report->command=core_step;
    }
    return report->display_status;
}
#else
static void delay_ms(unsigned ms) { delay_us(ms*1000); }
static unsigned dsi_read(unsigned off) { return read32(DSI0+off); }
static void dsi_write(unsigned off, unsigned v) { write32(DSI0+off,v); }
static int panel_pin(unsigned high)
{
    write32(RESET_GPIO+4,high<<1);
    return (read32(RESET_GPIO+4)&2)!=(high<<1);
}
static int link_ready(void)
{
    if ((read32(MMCC+0x2304)&read32(MMCC+0x2480)&(1u<<31))==0)
        return 0;
    if (!(read32(MMCC+0x5024)&1)) return 0;
    const unsigned off[]={0x2474,0x2308,0x2310,0x231c,0x2344,0x233c,0x2314};
    for (unsigned i=0;i<sizeof(off)/sizeof(*off);i++)
        if (read32(MMCC+off[i])>>31) return 0;
    return (read32(PHY0+0x4cc)&33)==33;
}

/* Runtime assignments avoid absolute function pointers in rodata. */
static int op3t_display_init(int (*prepare)(void), unsigned *index)
{
    if (!index) return BOARD_OFF;
    *index=0;
    if (!prepare) return BOARD_OFF;
    struct op3t_platform p;
    p.prepare=prepare;
    p.rd=read32;
    p.wr=write32;
    p.us=delay_us;
    struct op3t_bus b;
    b.ready=link_ready;
    b.read=dsi_read;
    b.write=dsi_write;
    b.delay_ms=delay_ms;
    b.reset_pin=panel_pin;
    int rc=op3t_start(&p,&b,index);
    if (!rc) {
        mark(8);
#ifdef OP3T_PANEL_TEST
        unsigned te_edges=0, te_high=0, prev=read32(0x100b004)&1;
        for (unsigned k=0;k<350;k++) {
            delay_us(100);
            unsigned cur=read32(0x100b004)&1;
            if (!prev && cur) te_edges++;
            if (cur) te_high++;
            prev=cur;
        }
        plog_hex("TE_EDGES",te_edges);
        plog_hex("TE_HIGH",te_high);
#endif
        rc=op3t_pattern(&b);
    }
#ifdef OP3T_PANEL_TEST
    if (rc && op3t_core(&p)) {
        plog_hex("HOST",read32(DSI0+HOST_CTRL));
        plog_hex("TPG",read32(DSI0+TPG_CTRL));
        plog_hex("PLL",read32(PHY0+0x4cc));
        plog_hex("READY",link_ready());
    }
#endif
    return rc;
}

static int prepare_board(void)
{
    struct op3t_platform p;
    p.prepare=0;
    p.rd=read32;
    p.wr=write32;
    p.us=delay_us;
    mark(2); /* all votes acknowledged */
    int rc=op3t_board_core(&p);
    if (!rc) mark(3);
    return rc;
}

#if defined(OP3T_FB_TEST) || defined(OP3T_DISPLAY_BRINGUP)
#include "op3t-mdp.h"
static int op3t_fb_init(int (*prepare)(void), unsigned *index)
{
    if (!index || !prepare) return BOARD_OFF;
    *index=0;
    struct op3t_platform p;
    p.prepare=prepare;
    p.rd=read32;
    p.wr=write32;
    p.us=delay_us;
    struct op3t_bus b;
    b.ready=link_ready;
    b.read=dsi_read;
    b.write=dsi_write;
    b.delay_ms=delay_ms;
    b.reset_pin=panel_pin;
    int rc=op3t_start(&p,&b,index);
    if (rc) return rc;
    mark(8);
    rc=op3t_window(&b,0,0,1080,1920);
    if (rc) return rc;
    const struct op3t_cmd wrctrld={0x15,1,2,{0x53,0x20}};
    rc=op3t_send(&b,&wrctrld,0);
    if (rc) return rc;
    const struct op3t_cmd brightness={0x15,1,2,{0x51,0xff}};
    rc=op3t_send(&b,&brightness,0);
    if (rc) return rc;
    op3t_mdp_init(&p,0x83401000u);
    return 0;
}

int op3t_test_fb(struct op3t_report *report)
{
    struct rpm_io io;
    io.read=read32;
    io.write=write32;
    io.delay_us=delay_us;
    mark(1);
    return op3t_power_then_display(&io,prepare_board,op3t_fb_init,report);
}

int op3t_mdp_border_hw(unsigned *intr_out, unsigned *flush_out, unsigned *dsists_out)
{
    struct op3t_platform p;
    p.prepare=0;
    p.rd=read32;
    p.wr=write32;
    p.us=delay_us;
    int done=op3t_mdp_kick_border(&p);
    if (intr_out) *intr_out=read32(MDP_TOP+0x14);
    if (flush_out) *flush_out=read32(MDP_CTL0+0x18);
    if (dsists_out) *dsists_out=read32(DSI0+0x00c);
    return done;
}

int op3t_mdp_kick_hw(unsigned *intr_out, unsigned *flush_out, unsigned *dsists_out)
{
    struct op3t_platform p;
    p.prepare=0;
    p.rd=read32;
    p.wr=write32;
    p.us=delay_us;
    int done=op3t_mdp_kick_vig0(&p);
    if (intr_out) *intr_out=read32(MDP_TOP+0x14);
    if (flush_out) *flush_out=read32(MDP_CTL0+0x18);
    if (dsists_out) *dsists_out=read32(DSI0+0x00c);
    return done;
}

void op3t_mdp_dump_hw(unsigned *ver, unsigned *top, unsigned *isel)
{
    if (ver) *ver=read32(MDP_TOP+0x00);
    if (top) *top=read32(MDP_CTL0+0x14);
    if (isel) *isel=read32(MDP_TOP+0x04);
}
int op3t_display_bringup(void)
{
    struct rpm_io io;
    struct op3t_report report;
    io.read=read32;
    io.write=write32;
    io.delay_us=delay_us;
    mark(1);
    int rc=op3t_power_then_display(&io,prepare_board,op3t_fb_init,&report);
    if (rc) return rc;
    write32(MDP_CTL0+0x00,0x01000002u);
    write32(MDP_CTL0+0x18,(1u<<0)|(1u<<6)|(1u<<17));
    return 0;
}
#endif

int op3t_display_cold_start(struct op3t_report *report)
{
    struct rpm_io io;
    io.read=read32;
    io.write=write32;
    io.delay_us=delay_us;
    mark(1);
    return op3t_power_then_display(&io,prepare_board,op3t_display_init,report);
}

#endif /* OP3T_GL_LINK_ONLY */
