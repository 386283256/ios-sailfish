/* Single-owner, polled GLINK v1 transport for the OP3T RPM edge only.
 * Never attach to a running OS. Caller owns the cold-boot endpoint.
 * All RAM accesses are aligned, ordered 32-bit device accesses.
 * Layout: msm8996 glink_smem_native_xprt.c, rpm-smd.c, rpm-smd-regulator.c. */
#pragma once
#include <stdint.h>
enum { RPM_BASE=0x68000, RPM_TOC=0x5f00, RPM_IRQ=0x9820010,
       RPM_TX=0x61703272, RPM_RX=0x72326170, RPM_REQ=0x716572,
       RPM_MSG=0x2367736d, RPM_LDO=0x616f646c, RPM_SMPS=0x61706d73 };
enum { RPM_OK, RPM_LAYOUT, RPM_BUSY, RPM_PROTOCOL, RPM_TIMEOUT, RPM_NACK };
struct rpm_io {
    uint32_t (*read)(unsigned);
    void (*write)(unsigned,uint32_t);
    void (*delay_us)(unsigned);
};
struct rpm_ring { unsigned addr, size; };
struct rpm_link {
    const struct rpm_io *io;
    struct rpm_ring tx,rx;
    unsigned remote, confirmed, ssr;
};
static inline unsigned rpm_span(const struct rpm_ring *q,unsigned i) {
    return q->addr+8+i%q->size;
}
static inline int rpm_discover(struct rpm_link *s,const struct rpm_io *io) {
    const unsigned toc=RPM_BASE+RPM_TOC;
    unsigned n=io->read(toc+4);
    s->io=io;
    s->ssr=0x10000;
    s->remote=s->confirmed=s->tx.size=s->rx.size=0;
    if (io->read(toc)!=0x67727430 || n<2 || n>20) return RPM_LAYOUT;
    for(unsigned i=0;i<n;i++) {
        unsigned a=toc+8+12*i, id=io->read(a);
        if(id!=RPM_TX && id!=RPM_RX) continue;
        struct rpm_ring *q=id==RPM_TX ? &s->tx : &s->rx;
        unsigned off=io->read(a+4), size=io->read(a+8);
        if(q->size || (off&3) || size!=0x3f8 || off>RPM_TOC-8-size)
            return RPM_LAYOUT;
        q->addr=RPM_BASE+off;
        q->size=size;
    }
    if(!s->rx.size || !s->tx.size ||
       (s->rx.addr<s->tx.addr+8+s->tx.size && s->tx.addr<s->rx.addr+8+s->rx.size))
        return RPM_LAYOUT;
    /* Only a single pending peer VERSION is valid on a cold endpoint. */
    unsigned tr=io->read(s->tx.addr), rw=io->read(s->rx.addr+4);
    unsigned rr=io->read(s->rx.addr);
    if(tr>=s->tx.size || rw>=s->rx.size || rr>=s->rx.size ||
       ((tr|rw|rr)&7) || tr!=io->read(s->tx.addr+4)) return RPM_BUSY;
    if(rw!=rr && ((rr+8)%s->rx.size!=rw ||
       io->read(rpm_span(&s->rx,rr))!=0x10000)) return RPM_BUSY;
    return RPM_OK;
}
static inline int rpm_push(struct rpm_link *s,const unsigned *buf,unsigned words) {
    const struct rpm_io *io=s->io;
    struct rpm_ring *q=&s->tx;
    unsigned r=io->read(q->addr), w=io->read(q->addr+4);
    if(r>=q->size || w>=q->size || ((r|w)&7) || !words || (words&1) || words>20)
        return RPM_PROTOCOL;
    if((w+q->size-r)%q->size + words*4+16>q->size) return RPM_BUSY;
    for(unsigned i=0;i<words;i++) io->write(rpm_span(q,w+4*i),buf[i]);
    io->write(q->addr+4,(w+4*words)%q->size);
    io->write(RPM_IRQ,1);
    return RPM_OK;
}
static inline int rpm_pull(struct rpm_link *s,unsigned buf[20]) {
    const struct rpm_io *io=s->io;
    struct rpm_ring *q=&s->rx;
    for(unsigned t=0;t<10000;t++) {
        unsigned r=io->read(q->addr), w=io->read(q->addr+4);
        if(r>=q->size || w>=q->size || ((r|w)&7)) return RPM_PROTOCOL;
        unsigned used=(w+q->size-r)%q->size;
        if(!used) { io->delay_us(10); continue; }
        buf[0]=io->read(rpm_span(q,r));
        buf[1]=io->read(rpm_span(q,r+4));
        unsigned op=buf[0]&65535, len=8;
        if(op==2) {
            if(buf[1]!=13 && buf[1]!=10) return RPM_PROTOCOL;
            len=24;
        } else if(op==9) {
            if(used<16) return RPM_PROTOCOL;
            unsigned n=io->read(rpm_span(q,r+8));
            if(n<20 || n>64) return RPM_PROTOCOL;
            len=16+((n+7)&~7u);
        } else if(op!=0 && op!=1 && op!=4) return RPM_PROTOCOL;
        if(used<len) return RPM_PROTOCOL;
        for(unsigned j=2;j<len/4;j++) buf[j]=io->read(rpm_span(q,r+4*j));
        io->write(q->addr,(r+len)%q->size);
        return RPM_OK;
    }
    return RPM_TIMEOUT;
}
/* The peer may announce its glink_ssr channel before rpm_requests.
 * Acknowledge only that exact name. Never send or accept SSR payloads. */
static inline int rpm_peer_open(struct rpm_link *s,const unsigned *f) {
    unsigned id=f[0]>>16;
    if(s->ssr<=65535 || f[1]!=10 || f[2]!=0x6e696c67 ||
       f[3]!=0x73735f6b || (f[4]&65535)!=0x72) return RPM_PROTOCOL;
    s->ssr=id;
    unsigned reply[]={(id<<16)|4,0};
    return rpm_push(s,reply,2);
}
static inline int rpm_handshake(struct rpm_link *s) {
    /* Negotiate version 1 without tracing. Local channel ID 1. */
    unsigned v[]={0x10000,0}, ack[]={0x10001,0}, f[20];
    unsigned open[]={0x10002,13,0x5f6d7072,0x75716572,0x73747365,0};
    int rc=rpm_push(s,v,2);
    if(rc) return rc;
    unsigned seen=0, offered=0;
    for(unsigned k=0;k<8;k++) {
        rc=rpm_pull(s,f);
        if(rc) return rc;
        unsigned op=f[0]&65535, id=f[0]>>16;
        if(op==0 && id==1 && (!(seen&1) || (offered && !f[1]))) {
            offered=f[1];
            rc=rpm_push(s,ack,2);
            seen|=1;
        } else if(op==1 && id==1 && !f[1] && !(seen&2)) {
            seen|=2;
        } else if(op==2 && (seen&4) && f[1]==10) {
            if((seen&8) && id==s->remote) return RPM_PROTOCOL;
            rc=rpm_peer_open(s,f);
        } else if(op==2 && (seen&4) && !(seen&8) && id!=s->ssr) {
            for(unsigned i=2;i<5;i++) if(f[i]!=open[i]) return RPM_PROTOCOL;
            if(f[5]&255) return RPM_PROTOCOL;
            s->remote=id;
            unsigned reply[]={(id<<16)|4,0};
            rc=rpm_push(s,reply,2);
            seen|=8;
        } else if(op==4 && id==1 && (seen&4) && !(seen&16)) {
            seen|=16;
        } else return RPM_PROTOCOL;
        if(rc) return rc;
        if(seen==3) {
            rc=rpm_push(s,open,6);
            if(rc) return rc;
            seen|=4;
        }
        if(seen==31) return RPM_OK;
    }
    return RPM_PROTOCOL;
}
/* Stop before any power request. Shares the production handshake path. */
static inline int op3t_rpm_connect(struct rpm_link *s,const struct rpm_io *io)
{
    int rc=rpm_discover(s,io);
    if(rc) return rc;
    rc=rpm_handshake(s);
    return rc ? rc+10 : RPM_OK;
}

#ifndef OP3T_VOTE_TRACE
#define OP3T_VOTE_TRACE(n) ((void)0)
#endif
static inline int op3t_rpm_votes(const struct rpm_io *io,unsigned *confirmed) {
    /* Active-set votes only. Do not remove any pre-existing votes on failure. */
    static const struct { unsigned type,id,uv,ma; } rails[]={
        {RPM_LDO,18,3300000,62},{RPM_SMPS,5,2150000,62},
        {RPM_LDO,2,1250000,18},{RPM_LDO,28,925000,17},
        {RPM_LDO,22,3000000,20}
    };
    struct rpm_link s;
    *confirmed=0;
    int rc=op3t_rpm_connect(&s,io);
    if(rc) return rc;
    for(unsigned i=0;i<6;i++) {
        OP3T_VOTE_TRACE(2*i);
        unsigned msg=0x33540001u+i;
        if (i<5) {
            unsigned tx[]={0x10009,0,64,0,RPM_REQ,56,msg,0,rails[i].type,rails[i].id,36,
                           0x6e657773,4,1,0x7675,4,rails[i].uv,0x616d,4,rails[i].ma};
            rc=rpm_push(&s,tx,20);
        } else {
            /* mmssnoc_gds_clk: mmxi id 0, rate in KHz, active set. */
            unsigned tx[]={0x10009,0,40,0,RPM_REQ,32,msg,0,0x69786d6d,0,12,
                           0x7a484b,4,40000};
            rc=rpm_push(&s,tx,14);
        }
        if(rc) return rc;
        unsigned f[20];
        rc=rpm_pull(&s,f);
        if(rc) return rc;
        if((f[0]&65535)==2 && (f[0]>>16)!=s.remote) {
            rc=rpm_peer_open(&s,f);
            if(rc) return rc;
            rc=rpm_pull(&s,f);
            if(rc) return rc;
        }
        if(f[0]!=((s.remote<<16)|9) || f[3] || f[4]!=RPM_REQ ||
           f[5]!=f[2]-8 || f[6]!=RPM_MSG || f[7]!=4 || f[8]!=msg)
            return RPM_PROTOCOL;
        if(f[2]!=20) return RPM_NACK;
        *confirmed=++s.confirmed;
        OP3T_VOTE_TRACE(2*i+1);
    }
    return RPM_OK;
}

/* Cold boot only. The caller must guarantee exclusive ownership before
 * entry. Keep RPM and display failure codes separate for early boot logs. */
struct op3t_report {
    unsigned votes, command;
    int rpm_status, display_status;
};
static inline int op3t_power_then_display(const struct rpm_io *io,
            int (*core_prepare)(void), int (*display)(int (*)(void),unsigned *),
            struct op3t_report *report)
{
    if (!report || !display || !core_prepare) return -1;
    report->command=0;
    report->display_status=-1;
    report->rpm_status=op3t_rpm_votes(io,&report->votes);
    if (report->rpm_status || report->votes!=6) return -1;
    report->display_status=display(core_prepare,&report->command);
    return report->display_status;
}
