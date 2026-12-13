/* OP3T single DSI0, MSM8996 v2, 1080p60 command mode.
 * Requires exclusive ownership. A board provider must first establish RPM
 * votes, interconnect access, core clocks, pin mux and unclamped lanes.
 * Register definitions and timing model: LineageOS msm8996, msm_mdss_io_8974,
 * mdss_dsi_host and mdss-dsi-pll-8996-util. See BRINGUP-NOTES.md. */
#pragma once
#include "op3t-dsi.h"
#ifndef OP3T_STAGE
#define OP3T_STAGE(n) ((void)0)
#endif

enum { DSI0 = 0x994000, PHY0 = 0x994400, MMCC = 0x8c0000,
       RESET_GPIO = 0x1018000, VDDI_GPIO = 0x102a000 };
enum { BOARD_OFF = 10, CORE_OFF, BUS_BUSY, PLL_UNLOCKED, LINK_OFF, LANES_BUSY };
struct op3t_platform {
    int (*prepare)(void); /* zero only with all four rails and bus ready */
    uint32_t (*rd)(unsigned);
    void (*wr)(unsigned, uint32_t);
    void (*us)(unsigned);
};
static inline int op3t_poll(const struct op3t_platform *p, unsigned addr,
                            unsigned mask, unsigned want)
{
    for (unsigned i=0; i<=100; ++i) {
        if ((p->rd(addr) & mask) == want) return 1;
        if (i<100) p->us(10);
    }
    return 0;
}
static inline int op3t_root(const struct op3t_platform *p,unsigned off,unsigned cfg)
{
    unsigned cmd=MMCC+off;
    if (!op3t_poll(p,cmd,1,0)) return 0;
    unsigned old=p->rd(cmd+4);
    if ((old&0x371f)==cfg) return 1;
    /* Never retune a running clock or silently replace fractional mode. */
    if (!(p->rd(cmd)>>31) || (old&0x3000)) return 0;
    p->wr(cmd+4,(old&~0x71fu)|cfg);
    p->wr(cmd,p->rd(cmd)|1);
    return op3t_poll(p,cmd,1,0) && (p->rd(cmd+4)&0x371f)==cfg;
}

static inline int op3t_core(const struct op3t_platform *p)
{
    /* Do not attempt DSI/PHY reads on a gated fabric. */
    const unsigned power = 1u<<31;
    if (!(p->rd(MMCC+0x2480) & power) || !(p->rd(MMCC+0x2304) & power))
        return 0;
    if (!(p->rd(MMCC+0x5024)&1)) return 0; /* parent AHB vote */
    return !((p->rd(MMCC+0x2474) | p->rd(MMCC+0x2308) |
              p->rd(MMCC+0x2310) | p->rd(MMCC+0x231c)) & power);
}
static inline void op3t_phy(const struct op3t_platform *p)
{
    p->wr(DSI0+0x12c,1);
    p->us(1000);
    p->wr(DSI0+0x12c,0);
    p->us(100);
    for (unsigned l=0; l<5; l++)
        p->wr(PHY0+0x164+128*l,op3t_regulator_settings[l]);
    p->wr(PHY0+0x4c,0x1c);
    p->wr(PHY0+0x18,1);
    for (unsigned l=0; l<5; l++) {
        unsigned base=PHY0+0x100+128*l;
        for (unsigned j=0; j<4; j++) p->wr(base+4*j,op3t_lane_config[4*l+j]);
        p->wr(base+0x14,0x88);
        for (unsigned j=0; j<8; j++)
            p->wr(base+0x18+4*j,op3t_panel_timings_phy_v2[8*l+j]);
        p->wr(base+0x38,op3t_strength_ctrl[2*l]);
        p->wr(base+0x3c,op3t_strength_ctrl[2*l+1]);
    }
    p->wr(PHY0+0x20,0x80);
    p->us(100);
    p->wr(PHY0+0x20,0);
    p->wr(PHY0+0x41c,1);
    p->wr(PHY0+0x18,1);
    p->wr(PHY0+0x1c,0x7f);
}
static inline void op3t_field(const struct op3t_platform *p, unsigned off,
                             unsigned value, unsigned bytes)
{
    for (unsigned i=0; i<bytes; i++) p->wr(PHY0+off+4*i,(value>>(8*i))&255);
}
static inline int op3t_pll(const struct op3t_platform *p)
{
    /* 1289 x 1944 x 60, RGB888, four lanes. N1=2, N2=3. */
    const uint64_t vco=1289ull*1944*60*6*2;
    const unsigned ratio=(vco<<20)/19200000;
    const unsigned period=(19200+62)/63; /* 31.5 kHz down-spread */
    const unsigned step=((((vco/19200)<<20)/1000*5/1000)*38+period-1)/period;
    static const struct { uint16_t off, val; } tune[] = {
        {0x04c,0x3c},{0x428,0},{0x4c0,1},{0x42c,48},{0x430,32},{0x43c,5},
        {0x46c,94},{0x470,0},{0x440,95},{0x444,0},{0x4e8,16},
        {0x400,4},{0x404,4},{0x4f0,9},{0x4f8,0},{0x4f4,0},{0x4fc,36},
        {0x500,27},{0x410,7},{0x4c4,18},{0x048,0},{0x020,32}
    };
    for (unsigned i=0; i<sizeof(tune)/sizeof(*tune); i++)
        p->wr(PHY0+tune[i].off,tune[i].val);
    p->us(10);
    p->wr(PHY0+0x20,0);
    p->wr(PHY0+0x48c,0);
    p->wr(PHY0+0x458,0);
    p->wr(PHY0+0x14,1);
    p->wr(PHY0+0x1c,255);
    p->wr(PHY0+0x490,ratio>>20);
    op3t_field(p,0x4b4,ratio&0xfffff,3);
    op3t_field(p,0x47c,((uint64_t)ratio*256>>20)/10,3);
    p->wr(PHY0+0x488,2);
    op3t_field(p,0x474,vco/1000000/2,2);
    op3t_field(p,0x448,40,2);
    p->wr(PHY0+0x504,3);
    p->wr(PHY0+0x458,0x2c);
    p->wr(PHY0+0x10,0x32);
    op3t_field(p,0x498,37,2);
    op3t_field(p,0x4a0,period-1,2);
    op3t_field(p,0x4a8,step,2);
    p->wr(PHY0+0x494,1);
    p->wr(PHY0+0x45c,0x10);
    p->wr(PHY0+0x48,1);
    return op3t_poll(p,PHY0+0x4cc,32,32) && op3t_poll(p,PHY0+0x4cc,33,33);
}
static inline void op3t_host(const struct op3t_platform *p)
{
    for (unsigned addr=DSI0+0x58; addr<=DSI0+0x60; addr+=8) {
        p->wr(addr,((1080*3+1)<<16)|0x39);
        p->wr(addr+4,(1920<<16)|1080);
    }
    p->wr(DSI0+0x2b4,1);
    p->wr(DSI0+0x40,8);
    p->wr(DSI0+0x44,0x13c2c);
    p->wr(DSI0+0x84,0x80000044);
    p->wr(DSI0+0xb0,0);
    p->wr(DSI0+0xc4,0xd30);
    p->wr(DSI0+0xcc,0);
    p->wr(DSI0+0xbc,0x3fd08);
    p->wr(DSI0+0x10c,0x03f03fc0);
    p->wr(DSI0+IRQ_CTRL,0x02000202);
    p->wr(DSI0+0x11c,0x23f);
    p->wr(DSI0+0xac,0);
    p->wr(DSI0+TPG_CTRL,0);
    p->wr(DSI0+HOST_CTRL,0x1f5);
}
static inline int op3t_start(const struct op3t_platform *p, const struct op3t_bus *b,
                             unsigned *index)
{
    *index=0;
    int preparation=p->prepare();
    if (preparation) return preparation;
    if (!op3t_core(p)) return CORE_OFF;
    if (p->rd(MMCC+0x2164)&0x371f) return LINK_OFF;
    /* Require output enable and GPIO function, never remux a live pin. */
    if ((p->rd(VDDI_GPIO)&0x23c)!=0x200 || (p->rd(RESET_GPIO)&0x23c)!=0x200)
        return OP3T_PIN_ERROR;
    OP3T_STAGE(4);
    if ((p->rd(DSI0+HOST_CTRL)&1) || (p->rd(PHY0+0x48)&1)) return BUS_BUSY;
    p->wr(VDDI_GPIO+4,2);
    p->us(2000);
    if (!(p->rd(VDDI_GPIO+4)&2) || op3t_panel_reset(b)) return OP3T_PIN_ERROR;
    OP3T_STAGE(5);
    op3t_phy(p);
    op3t_host(p);
    OP3T_STAGE(6);
    if (!op3t_pll(p)) return PLL_UNLOCKED;
    /* The DSI0 PLL must be running before selecting it on either root. */
    if (!op3t_root(p,0x2120,0x100) || !op3t_root(p,0x2000,0x100)) return LINK_OFF;
    static const unsigned branches[]={0x2344,0x233c,0x2314};
    for (unsigned i=0; i<3; i++) {
        unsigned a=MMCC+branches[i];
        p->wr(a,p->rd(a)|1);
        if (!op3t_poll(p,a,1u<<31,0)) return LINK_OFF;
    }
    p->wr(DSI0+HOST_CTRL,0x1f4);
    p->wr(DSI0+0x11c,0x23f);
    p->wr(DSI0+0x118,1);
    p->wr(DSI0+0x118,0);
    p->wr(DSI0+HOST_CTRL,0x1f5);
    if (!op3t_poll(p,DSI0+0xa8,15,15)) return LANES_BUSY;
    OP3T_STAGE(7);
    return op3t_panel_sequence(b,1,index);
}
