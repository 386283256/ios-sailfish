/* OnePlus 3T DSI0 command-mode transport. Caller owns the bus exclusively,
 * with PHY locked, rails stable, host configured and interrupts masked at CPU.
 * Offsets relative to DSI0. Register and packet layout from LineageOS
 * android_kernel_oneplus_msm8996, mdss_dsi_host.c and mdss_dsi_cmd.h. */
#pragma once
#include "op3t-panel.h"

struct op3t_bus {
    int (*ready)(void); /* must not touch the unpowered DSI bus */
    uint32_t (*read)(unsigned);
    void (*write)(unsigned, uint32_t); /* ordered, including FIFO writes */
    void (*delay_ms)(unsigned);
    int (*reset_pin)(unsigned);
};

enum {
    HOST_CTRL = 4, DMA_CTRL = 0x3c, DMA_LEN = 0x4c, TRIGGER = 0x90,
    IRQ_CTRL = 0x110, TPG_CTRL = 0x15c, FIFO = 0x17c, FIFO_RESET = 0x1ec,
    DMA_DONE = 1, DMA_ERROR = 1u << 24, IRQ_MASKS = 0x2222aa02,
    DMA_LP = 1u << 26, DMA_EMBED = 1u << 28
};
enum op3t_result {
    OP3T_OK, OP3T_NOT_READY, OP3T_BAD_PACKET, OP3T_PIN_ERROR,
    OP3T_STALE, OP3T_TIMEOUT, OP3T_TX_ERROR
};

static inline int op3t_encode(const struct op3t_cmd *c, uint32_t words[2])
{
    uint32_t h = 0x80000000u | ((uint32_t)c->dtype << 16);
    words[1] = 0;
    if (c->dtype == 0x39 && c->len >= 1 && c->len <= sizeof(c->data)) {
        words[0] = h | 0x40000000u | c->len;
        words[1] = 0xffffffffu;
        for (unsigned i = 0; i < c->len; i++)
            words[1] ^= (uint32_t)(0xff ^ c->data[i]) << (8*i);
        return 8;
    }
    if (c->len != 2 || (c->dtype != 5 && c->dtype != 0x15) ||
        (c->dtype == 5 && c->data[1]))
        return 0;
    words[0] = h | c->data[0] | ((uint32_t)c->data[1] << 8);
    return 4;
}

static inline int op3t_host_ready(const struct op3t_bus *b)
{
    return b->ready() && (b->read(HOST_CTRL) & 7) == 5 &&
           b->read(TPG_CTRL) == 0;
}

/* TPG has 64 bytes. Pad to pairs of words without increasing DMA_LEN. */
static inline int op3t_fifo(const struct op3t_bus *b, const uint32_t *words,
                            unsigned len, int lp, unsigned wait_ms)
{
    if (!len || (len&3) || len>64) return OP3T_BAD_PACKET;
    if (!op3t_host_ready(b)) return OP3T_NOT_READY;
    uint32_t saved = b->read(DMA_CTRL);
    uint32_t masks = b->read(IRQ_CTRL) & IRQ_MASKS;
    b->write(IRQ_CTRL, masks | DMA_DONE);
    if (b->read(IRQ_CTRL) & (DMA_DONE | DMA_ERROR)) return OP3T_STALE;
    b->write(DMA_CTRL, DMA_EMBED | (lp ? DMA_LP : 0));
    b->write(TPG_CTRL, 0x30006);
    for (unsigned i=0; i<len/4; ++i) b->write(FIFO, words[i]);
    if (len & 4) b->write(FIFO,0);
    b->write(DMA_LEN, len);
    b->write(TRIGGER, 1);
    int rc = OP3T_TIMEOUT;
    for (unsigned t = 0; t <= 100; t++) {
        uint32_t status = b->read(IRQ_CTRL);
        if (status & DMA_ERROR) { rc = OP3T_TX_ERROR; break; }
        if (status & DMA_DONE) { rc = OP3T_OK; break; }
        if (t < 100) b->delay_ms(1);
    }
    b->write(FIFO_RESET, 1);
    b->write(FIFO_RESET, 0);
    b->write(TPG_CTRL, 0);
    b->write(DMA_CTRL, saved);
    b->write(IRQ_CTRL, masks | DMA_DONE);
    if (rc == OP3T_OK && wait_ms) b->delay_ms(wait_ms);
    return rc;
}

static inline int op3t_send(const struct op3t_bus *b, const struct op3t_cmd *c, int lp)
{
    uint32_t words[2];
    int len = op3t_encode(c, words);
    if (!len) return OP3T_BAD_PACKET;
    return op3t_fifo(b,words,len,lp,c->wait_ms);
}

/* One DCS long write. The count excludes both header and alignment bytes. */
static inline int op3t_long(const struct op3t_bus *b, const uint8_t *bytes, unsigned n)
{
    if (!n || n>60) return OP3T_BAD_PACKET;
    uint32_t packet[16];
    packet[0]=0xc0390000u|n;
    for (unsigned i=0;i<n;i+=4) {
        uint32_t value=0;
        for (unsigned j=0;j<4;j++)
            value|=(uint32_t)(i+j<n ? bytes[i+j] : 255)<<(8*j);
        packet[1+i/4]=value;
    }
    return op3t_fifo(b,packet,4+((n+3)&~3u),0,0);
}

static inline int op3t_window(const struct op3t_bus *b, unsigned x, unsigned y,
                              unsigned w, unsigned h)
{
    if (!w || !h || x>=1080 || y>=1920 || w>1080-x || h>1920-y)
        return OP3T_BAD_PACKET;
    unsigned right=x+w-1, bottom=y+h-1;
    uint8_t cols[]={0x2a,x>>8,x,right>>8,right};
    uint8_t rows[]={0x2b,y>>8,y,bottom>>8,bottom};
    int rc=op3t_long(b,cols,sizeof(cols));
    return rc ? rc : op3t_long(b,rows,sizeof(rows));
}

/* Diagnostic only. 114x114 pixels, 38 columns per color, 19 pixels/packet.
 * Restore the native address window before changing brightness. */
static inline int op3t_pattern(const struct op3t_bus *b)
{
    int rc=op3t_window(b,483,903,114,114);
    if (rc) return rc;
    uint8_t buf[58];
    for (unsigned i=0;i<114*6;i++) {
        buf[0]=i ? 0x3c : 0x2c;
        for (unsigned j=0;j<57;j++) buf[1+j]=(j%3==(i%6)/2) ? 255 : 0;
        rc=op3t_long(b,buf,sizeof(buf));
        if (rc) return rc;
    }
    rc=op3t_window(b,0,0,1080,1920);
    if (rc) return rc;
    const struct op3t_cmd wrctrld={0x15,1,2,{0x53,0x20}};
    rc=op3t_send(b,&wrctrld,0);
    if (rc) return rc;
    const struct op3t_cmd brightness={0x15,1,2,{0x51,0xff}};
    return op3t_send(b,&brightness,0);
}

/* Non-LP11-init panel. Run after VDDI, before turning on the PHY. */
static inline int op3t_panel_reset(const struct op3t_bus *b)
{
    for (unsigned i = 0; i < sizeof(op3t_reset_sequence); i += 2) {
        if (b->reset_pin(op3t_reset_sequence[i])) return OP3T_PIN_ERROR;
        b->delay_ms(op3t_reset_sequence[i+1]);
    }
    return OP3T_OK;
}

/* Index is zero-based. On error do not continue the vendor sequence. */
static inline int op3t_panel_sequence(const struct op3t_bus *b, int on, unsigned *index)
{
    *index = 0;
    if (!op3t_host_ready(b)) return OP3T_NOT_READY;
    const struct op3t_cmd *cmd = on ? op3t_on_lp : op3t_off_hs;
    unsigned count = (on ? sizeof(op3t_on_lp) : sizeof(op3t_off_hs)) / sizeof(*cmd);
    for (; *index < count; ++*index) {
        int rc = op3t_send(b, cmd + *index, on);
        if (rc) return rc;
    }
    return OP3T_OK;
}
