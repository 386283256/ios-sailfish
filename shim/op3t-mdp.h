/* MSM8996 MDP5 splash pipeline: VIG0 -> LM0 -> PP0 -> CTL0 -> INTF1 (DSI0).
 * Register offsets from out/oneplus3t-live.dts and XNU patches 0164/0167. */
#pragma once
#include "op3t-display.h"

enum {
    MDP_TOP  = 0x901000,
    MDP_CTL0 = 0x902000,
    MDP_VIG0 = 0x905000,
    MDP_LM0  = 0x945000,
    MDP_PP0  = 0x971000
};

static inline void op3t_mdp_clks(const struct op3t_platform *p)
{
    p->wr(MMCC + 0x2454, p->rd(MMCC + 0x2454) | 1u); /* smmu_mdp_ahb_clk */
    op3t_poll(p, MMCC + 0x2454, 0x80000001u, 1u);
    p->wr(MMCC + 0x2458, p->rd(MMCC + 0x2458) | 1u); /* smmu_mdp_axi_clk */
    op3t_poll(p, MMCC + 0x2458, 1u, 1u);
    op3t_root(p, 0x2080, 0);                         /* vsync_clk_src = XO */
    p->wr(MMCC + 0x2328, p->rd(MMCC + 0x2328) | 1u); /* mdss_vsync_clk */
    op3t_poll(p, MMCC + 0x2328, 0x80000001u, 1u);
}

static inline void op3t_mdp_init(const struct op3t_platform *p, unsigned fb_addr)
{
    op3t_mdp_clks(p);
    unsigned size = (1920u << 16) | 1080u;
    p->wr(MDP_TOP + 0x04, 1u << 8);                 /* DISP_INTF_SEL: INTF1 = DSI0 */

    p->wr(MDP_VIG0 + 0x00, size);                   /* SRC_SIZE */
    p->wr(MDP_VIG0 + 0x04, size);                   /* SRC_IMG_SIZE */
    p->wr(MDP_VIG0 + 0x08, 0);                      /* SRC_XY */
    p->wr(MDP_VIG0 + 0x0c, size);                   /* OUT_SIZE */
    p->wr(MDP_VIG0 + 0x10, 0);                      /* OUT_XY */
    p->wr(MDP_VIG0 + 0x14, fb_addr);                /* SRC0_ADDR */
    p->wr(MDP_VIG0 + 0x24, 1080u * 3u);             /* SRC_YSTRIDE0 (0xca8) */
    p->wr(MDP_VIG0 + 0x30, 0x0002243fu);            /* SRC_FORMAT: RGB888 3bpp */
    p->wr(MDP_VIG0 + 0x34, 0x00020001u);            /* SRC_UNPACK_PATTERN: B, G, R */
    p->wr(MDP_VIG0 + 0x38, 0x80000000u);            /* SRC_OP_MODE: SW_PIX_EXT_OVERRIDE */
    for (unsigned c = 0; c < 3; c++) {
        unsigned base = MDP_VIG0 + 0x100 + c * 0x10;
        p->wr(base + 0x00, 0);                      /* SW_PIX_EXT_LR */
        p->wr(base + 0x04, 0);                      /* SW_PIX_EXT_TB */
        p->wr(base + 0x08, size);                   /* SW_PIX_EXT_REQ_PIXELS */
    }
    p->wr(MDP_VIG0 + 0x204, 0);                     /* SCALE_CONFIG */

    p->wr(MDP_LM0 + 0x00, 0);                       /* OP_MODE */
    p->wr(MDP_LM0 + 0x04, size);                    /* OUT_SIZE */
    p->wr(MDP_LM0 + 0x08, 0);                       /* BORDER_COLOR_0 */
    p->wr(MDP_LM0 + 0x20, 0x00000100u);             /* BLEND0_OP */
    p->wr(MDP_LM0 + 0x24, 0x000000ffu);             /* BLEND0_CONST_ALPHA */
    p->wr(MDP_LM0 + 0x28, 0);                       /* BLEND0_BG_ALPHA */

    p->wr(MDP_PP0 + 0x00, 0);                       /* TEAR_CHECK_EN: SW trigger */

    p->wr(MDP_CTL0 + 0x14, (1u << 17) | (2u << 4)); /* TOP: cmd mode + INTF1/DSI0 */
    p->wr(MDP_CTL0 + 0x20, 0);                      /* CTL0_PACK_3D */
}

static inline int op3t_mdp_kick(const struct op3t_platform *p)
{
    p->wr(MDP_TOP + 0x18, 1u << 8);                 /* INTR_CLEAR: PP0_DONE */
    p->wr(MDP_CTL0 + 0x1c, 1);                      /* CTL0_START */
    for (unsigned i = 0; i < 100; i++) {
        if (p->rd(MDP_TOP + 0x14) & (1u << 8)) return 1;
        p->us(1000);
    }
    return 0;
}

static inline int op3t_mdp_kick_border(const struct op3t_platform *p)
{
    p->wr(MDP_LM0 + 0x08, 0x00ff0000u);             /* solid red border */
    p->wr(MDP_CTL0 + 0x00, 0x01000000u);            /* BORDER_COLOR only, no VIG0 */
    p->wr(MDP_CTL0 + 0x18, (1u << 6) | (1u << 17)); /* FLUSH: LM0 | CTL0 */
    return op3t_mdp_kick(p);
}

static inline int op3t_mdp_kick_vig0(const struct op3t_platform *p)
{
    p->wr(MDP_CTL0 + 0x00, 0x01000002u);            /* BORDER_COLOR | VIG0@STAGE0 */
    p->wr(MDP_CTL0 + 0x18, (1u << 0) | (1u << 6) | (1u << 17)); /* FLUSH: VIG0|LM0|CTL0 */
    return op3t_mdp_kick(p);
}

