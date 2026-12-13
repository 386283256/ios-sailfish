/* Diagnostic only. Called after active RPM votes. Do not change global
 * voltage corners, shared root rates, or mux a pin out of another function. */
#pragma once
#include "op3t-display.h"
#ifndef OP3T_CORE_STEP
#define OP3T_CORE_STEP(n) ((void)0)
#endif
enum {
    CORE_PLL=20, CORE_PARENT, CORE_DOMAIN, CORE_FABRIC, CORE_RATE,
    CORE_BRANCH, CORE_CLAMP, CORE_GPIO, CORE_IN_USE
};
enum { GCC_PLL=0x300000, GCC_VOTE=0x352000, MMSS_CLAMP=0x828014 };

static inline int op3t_branch(const struct op3t_platform *p,unsigned off)
{
    unsigned addr=MMCC+off;
    unsigned value=p->rd(addr);
    if (!(value&1)) p->wr(addr,value|1);
    /* MMAGIC AHB and CFG AHB have shared/check_enable_bit halt handling. */
    unsigned mask=(off==0x5024 || off==0x5054) ? 1u : 0x80000001u;
    return op3t_poll(p,addr,mask,1);
}

static inline int op3t_domain(const struct op3t_platform *p,unsigned off,unsigned status)
{
    unsigned ctrl=p->rd(MMCC+off);
    if (ctrl&6) return 0; /* hardware control or override */
    if (ctrl&1) p->wr(MMCC+off,ctrl&~1u);
    p->us(1);
    if (!op3t_poll(p,MMCC+status,1u<<31,1u<<31)) return 0;
    p->us(2);
    return !(p->rd(MMCC+off)&7);
}

static inline int op3t_output(const struct op3t_platform *p,unsigned addr)
{
    unsigned cfg=p->rd(addr);
    if (cfg&0x3c) return 0;
    if (!(cfg&0x200)) {
        p->wr(addr+4,0);
        unsigned drive=addr==RESET_GPIO ? 3u<<6 : cfg&0x1c0;
        p->wr(addr,(cfg&~0x1ffu)|drive|0x200);
    }
    return (p->rd(addr)&0x23c)==0x200;
}

static inline int op3t_board_core(const struct op3t_platform *p)
{
    if ((p->rd(VDDI_GPIO)|p->rd(RESET_GPIO))&0x3c) return CORE_GPIO;
    if ((p->rd(MMCC+0x2314)|p->rd(MMCC+0x233c))&1) return CORE_IN_USE;
    /* The 600 MHz PLL is shared. Only use an existing active AP vote. */
    if (!(p->rd(GCC_VOTE)&1) || !(p->rd(GCC_PLL)&(1u<<30))) return CORE_PLL;
    if (!op3t_domain(p,0x247c,0x2480)) return CORE_PARENT;
    if (!op3t_domain(p,0x2304,0x2304)) return CORE_DOMAIN;
    unsigned axi=MMCC+0x2310;
    p->wr(axi,p->rd(axi)|0x6000);
    p->us(2);
    OP3T_CORE_STEP(1);
    if (!op3t_branch(p,0x5024)) return CORE_FABRIC;
    /* Disable NoC FSM on mmss_mmagic_cfg_ahb_clk (mmcc-msm8996.c). */
    p->wr(MMCC+0x5054,p->rd(MMCC+0x5054)&~(1u<<15));
    OP3T_CORE_STEP(2);
    if (!op3t_branch(p,0x5054)) return CORE_FABRIC;
    OP3T_CORE_STEP(3);
    if (!op3t_branch(p,0x5018)) return CORE_FABRIC;
    OP3T_CORE_STEP(4);
    if (!op3t_branch(p,0x2478)) return CORE_FABRIC;
    OP3T_CORE_STEP(5);
    if (!op3t_branch(p,0x2474)) return CORE_FABRIC;
    OP3T_CORE_STEP(6);
    if (!op3t_branch(p,0x2308)) return CORE_BRANCH;
    OP3T_CORE_STEP(7);
    if (!op3t_branch(p,0x2310)) return CORE_BRANCH;
    OP3T_CORE_STEP(8);
    if (!op3t_root(p,0x2040,0x507) || !op3t_root(p,0x2160,0)) return CORE_RATE;
    OP3T_CORE_STEP(9);
    if (!op3t_branch(p,0x231c) || !op3t_core(p)) return CORE_BRANCH;
    OP3T_CORE_STEP(10);
    /* Rev 1.4.0.1: DSI0 clamp and shared PHY reset hold. Do not clear
     * an inherited ULPS state or disturb DSI1. */
    if (p->rd(MMSS_CLAMP)&0x400083ffu) return CORE_CLAMP;
    if (!op3t_output(p,VDDI_GPIO) || !op3t_output(p,RESET_GPIO)) return CORE_GPIO;
    return 0;
}
