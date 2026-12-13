/*
 * Pixel 1 (sailfish, MSM8996) shim. Screen: the bootloader's splash setup
 * (MDP VIG0 -> LM0 -> CTL0 -> INTF1/DSI0, command-mode panel), see console.c.
 * Progress also goes to the pstore console zone; after the PSCI reset read it
 * from Android: adb root; adb shell cat /sys/fs/pstore/console-ramoops-0
 */
#include <stdint.h>
#include "console.h"
#include "loader.h"
#include "pstore.h"

#if defined(ONEPLUS3T) && (defined(OP3T_DISPLAY_PREFLIGHT) || defined(OP3T_PANEL_TEST) || defined(OP3T_GL_LINK_ONLY) || defined(OP3T_CORE_ONLY) || defined(OP3T_FB_TEST))
#include "op3t-rpm.h"
#if defined(OP3T_PANEL_TEST) || defined(OP3T_CORE_ONLY) || defined(OP3T_FB_TEST)
#include "op3t-core.h"
#endif
#ifdef OP3T_PANEL_TEST
int op3t_display_cold_start(struct op3t_report *report);
#endif
#endif

#define PSCI_SYSTEM_RESET	0x84000009UL
#define APSS_WDT		0x9830000UL	/* qcom,wdt@9830000, 32768 Hz ticks */
#define WDT_RST			0x04
#define WDT_EN			0x08
#define WDT_BARK		0x10
#define WDT_BITE		0x14

#define rsr(r) ({ uint64_t _v; __asm__ volatile("mrs %0, " r : "=r"(_v)); _v; })

static inline uint32_t rd32(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr32(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

#if defined(ONEPLUS3T) && defined(OP3T_DISPLAY_PREFLIGHT)
static uint32_t rpm_read32(unsigned a) { return rd32(a); }
#endif

static void __attribute__((noreturn)) psci_reset(void)
{
	register uint64_t x0 __asm__("x0") = PSCI_SYSTEM_RESET;
	__asm__ volatile("dsb sy; smc #0" : "+r"(x0) : : "memory");
	for (;;)
		__asm__ volatile("wfe");
}

static void delay_ms(unsigned ms)
{
	uint64_t end = rsr("cntpct_el0") + rsr("cntfrq_el0") / 1000 * ms;
	while (rsr("cntpct_el0") < end)
		;
}

/*
 * The payload (tools/mkpayload.py) is appended to this Image at _end by
 * build-pixel.sh: LK decompresses the kernel to 0x80080000 and the room up to
 * the DTB at 0x82600000 is ~37 MB. (The ramdisk slot is no good: LK forces it
 * to 0x82800000, refused a 24 MiB one, and it runs into ramoops at 13 MiB.)
 */
#ifdef ONEPLUS3T
#define SHIM_NAME	"oneplus3t loader"
#else
#define SHIM_NAME	"pixel1 (sailfish) loader"
#endif
#define TAGS_ADDR	0x82600000UL	/* Pixel 1: where LK puts the DTB (fallback) */

extern char _end[];

void shim_main(uint64_t dtb)
{
#ifdef DISP_PROBE
	/* Screen-only test: paint white and keep kicking for ~40 s. The APSS
	 * watchdog from the bootloader is left running: if nothing is visible,
	 * the bite still brings Android back. */
	con_clear(0xffffff);
	con_str("DISP", "probe: this text means the ABL splash path works");
	con_skip();
	for (int i = 0; i < 40; i++) {
		con_flush();
		delay_ms(1000);
	}
	return;
#endif
	/* The bootloader leaves the APSS watchdog running (bite 30 s after entry). */
	uint32_t wdt_en = rd32(APSS_WDT + WDT_EN), wdt_bite = rd32(APSS_WDT + WDT_BITE);
	wr32(APSS_WDT + WDT_EN, 0);
	__asm__ volatile("dsb sy" ::: "memory");

	plog_init();
	plog_str("SHIM: " SHIM_NAME "\n");
	plog_hex("WDT_EN was", wdt_en);
	plog_hex("WDT_BITE", wdt_bite);
	plog_hex("DTB", dtb);
	plog_hex("PAYLOAD", (uintptr_t)_end);

#if defined(ONEPLUS3T) && defined(OP3T_FB_TEST)
    extern int op3t_test_fb(struct op3t_report *report);
    extern int op3t_mdp_border_hw(unsigned *intr_out, unsigned *flush_out, unsigned *dsists_out);
    extern int op3t_mdp_kick_hw(unsigned *intr_out, unsigned *flush_out, unsigned *dsists_out);
    extern void op3t_mdp_dump_hw(unsigned *ver, unsigned *top, unsigned *isel);
    struct op3t_report report;
    int rc=op3t_test_fb(&report);
    if (!rc) {
        unsigned b_intr=0, b_flush=0, b_dsi=0;
        unsigned v_intr=0, v_flush=0, v_dsi=0, v_done=0;
        unsigned ver=0, top=0, isel=0;
        int b_done=op3t_mdp_border_hw(&b_intr,&b_flush,&b_dsi);
        if (b_done) {
            delay_ms(2000);
            con_clear(BLUE);
            con_str("OP3T", "MDP5 FRAMEBUFFER OK!");
            con_str("FB", "0x83401000 1080x1920 RGB888");
            con_str("NEXT", "XNU CONSOLE + IOS 16");
            __asm__ volatile("dsb sy" ::: "memory");
            v_done=op3t_mdp_kick_hw(&v_intr,&v_flush,&v_dsi);
            delay_ms(6000);
        } else {
            delay_ms(4000);
        }
        op3t_mdp_dump_hw(&ver,&top,&isel);
        for (unsigned j=0;j<16;j++) {
            plog_hex("B_DONE",b_done);
            plog_hex("B_INTR",b_intr);
            plog_hex("B_FLUSH",b_flush);
            plog_hex("B_DSI",b_dsi);
            plog_hex("V_DONE",v_done);
            plog_hex("V_INTR",v_intr);
            plog_hex("V_FLUSH",v_flush);
            plog_hex("V_DSI",v_dsi);
            plog_hex("MDPVER",ver);
            plog_hex("CTLTOP",top);
            plog_hex("INTFSEL",isel);
        }
        psci_reset();
    } else {
        for (unsigned j=0;j<20;j++) {
            plog_hex("OP3T-FB",0xdead);
            plog_hex("RPMERR",report.rpm_status);
            plog_hex("VOTES",report.votes);
            plog_hex("DISPLAY",report.display_status);
            plog_hex("COMMAND",report.command);
        }
        delay_ms(1000);
        psci_reset();
    }
#endif
#if defined(ONEPLUS3T) && defined(OP3T_CORE_ONLY)
    extern int op3t_test_core(struct op3t_report *report);
    struct op3t_report report;
    int rc=op3t_test_core(&report);
    unsigned slot;
    if (!rc) slot=0;
    else if (report.rpm_status) slot=10;
    else if (report.command>=1 && report.command<=9) slot=report.command;
    else slot=10;
    for (unsigned j=0;j<20;j++) {
        plog_hex("OP3T-CORE",slot);
        plog_hex("RPMERR",report.rpm_status);
        plog_hex("VOTES",report.votes);
        plog_hex("CORERC",report.display_status);
        plog_hex("CLAMP",report.command);
    }
    delay_ms(1000+3000*slot);
    psci_reset();
#endif
#if defined(ONEPLUS3T) && defined(OP3T_VOTES_ONLY)
    extern int op3t_test_votes(unsigned *count);
    unsigned count=0;
    int status=op3t_test_votes(&count);
    for(unsigned j=0;j<20;j++) {
        plog_hex("OP3T-VOTES",count);
        plog_hex("RPMERR",status);
    }
    /* Shortest wait for complete success. Never touch the DSI host. */
    delay_ms(1000+8000*(5-count));
    psci_reset();
#endif
#if defined(ONEPLUS3T) && defined(OP3T_GL_LINK_ONLY)
    extern int op3t_test_link(void);
    int link_status=op3t_test_link();
    unsigned link_slot=link_status==0 ? 0 : link_status<10 ? 1 :
                       link_status==10+RPM_TIMEOUT ? 2 : 3;
    for(unsigned j=0;j<20;j++) plog_hex("OP3T-LINK",link_status);
    delay_ms(1000+10000*link_slot);
    psci_reset();
#endif
#if defined(ONEPLUS3T) && defined(OP3T_PANEL_TEST)
    struct op3t_report report;
    int rc=op3t_display_cold_start(&report);
    unsigned slot;
    if (!rc) slot=1; /* leave the test pattern visible for 8 s */
    else if (report.rpm_status) {
        if (report.votes) slot=2;
        else if (report.rpm_status==RPM_TIMEOUT+10) slot=0;
        else if (report.rpm_status>=10) slot=7;
        else if (report.rpm_status==RPM_LAYOUT || report.rpm_status==RPM_BUSY) slot=8;
        else slot=9;
    }
    else if (rc==CORE_PLL || rc==CORE_PARENT || rc==CORE_DOMAIN) slot=3;
    else if (rc==CORE_GPIO || rc==CORE_CLAMP || rc==CORE_IN_USE) slot=4;
    else if (rc>=CORE_PLL || rc==CORE_OFF) slot=5;
    else slot=6; /* reached display controller / PHY */
    for (unsigned j=0;j<20;j++) {
        plog_hex("OP3T-PANEL",slot);
        plog_hex("RPMERR",report.rpm_status);
        plog_hex("VOTES",report.votes);
        plog_hex("DISPLAY",report.display_status);
        plog_hex("COMMAND",report.command);
    }
    delay_ms(1000+7000*slot);
    psci_reset();
#endif
#if defined(ONEPLUS3T) && defined(OP3T_DISPLAY_PREFLIGHT)
    /* Observe only. No access to DSI, PHY or the MDP aperture. */
    struct rpm_io ro;
    ro.read=rpm_read32;
    ro.write=0;
    ro.delay_us=0;
    struct rpm_link link;
    unsigned status=rpm_discover(&link,&ro);
    static const struct { char label[8]; unsigned addr; } sample[]={
        {"PARENT",0x8c5024},{"MAGIC",0x8c247c},{"MDSS",0x8c2304},
        {"MAXI",0x8c2474},{"AHB",0x8c2308},{"AXI",0x8c2310},
        {"MDP",0x8c231c},{"BROOT",0x8c2124},{"PROOT",0x8c2004},
        {"EROOT",0x8c2164},{"RSTCFG",0x1018000},{"VDDICFG",0x102a000}
    };
    unsigned values_pre[sizeof(sample)/sizeof(*sample)];
    for(unsigned i=0;i<sizeof(sample)/sizeof(*sample);i++)
        values_pre[i]=rd32(sample[i].addr);
    for(unsigned j=0;j<20;j++){
        plog_hex("OP3T-PRE-RPM",status);
        for(unsigned i=0;i<sizeof(sample)/sizeof(*sample);i++)
            plog_hex(sample[i].label,values_pre[i]);
    }
    /* Fallback when charger loses pstore. Slots encode transport readiness
     * and whether the complete sampled handoff passes minimum checks. */
    unsigned core=(values_pre[0]&1) && (values_pre[1]>>31) && (values_pre[2]>>31) &&
        !((values_pre[3]|values_pre[4]|values_pre[5]|values_pre[6])>>31);
    unsigned roots=(values_pre[7]&0x371f)==0x100 && (values_pre[8]&0x371f)==0x100 &&
        !(values_pre[9]&0x371f);
    unsigned pins=(values_pre[10]&0x23c)==0x200 && (values_pre[11]&0x23c)==0x200;
    unsigned slot=status==RPM_LAYOUT ? 3 : status==RPM_BUSY ? 2 : !(core && roots && pins);
    plog_hex("PRESLOT",slot);
    delay_ms(1000+15000*slot);
    psci_reset();
#endif
#if defined(ONEPLUS3T) && defined(OP3T_DISPLAY_SNAPSHOT)
	/* MMSS clock controller only. Never touch the MDSS bus with clocks off. */
	static const struct { char label[8]; unsigned offset; } regs[] = {
		{"GDSC",0x2304}, {"MAGIC",0x247c}, {"AHB",0x2308},
		{"AXI",0x2310}, {"MDP",0x231c}, {"PCLK",0x2314},
		{"BYTE",0x233c}, {"ESC",0x2344}, {"VSYNC",0x2328}
	};
	uint32_t values[sizeof(regs)/sizeof(regs[0])];
	for (unsigned j=0; j<sizeof(regs)/sizeof(regs[0]); ++j)
		values[j]=rd32(0x8c0000UL + regs[j].offset);
	for (int i=0; i<24; ++i) {
		plog_str("OP3T-DISPLAY\n");
		for (unsigned j=0; j<sizeof(regs)/sizeof(regs[0]); ++j)
			plog_hex(regs[j].label,values[j]);
	}
#ifdef OP3T_DISPLAY_TIMED
	/* GDSCR bit 31 is power on; CBCR bit 31 is branch off.
	 * Do not enable rails or touch MDSS itself in this snapshot. */
	uint32_t off = values[2] | values[3] | values[4] |
		values[5] | values[6] | values[7];
	unsigned ms = !(values[0] >> 31) ? 1000 :
		(off >> 31) ? 16000 : 31000;
	for (unsigned j = 0; j < 20; ++j)
		plog_hex("WAIT_MS", ms);
	delay_ms(ms);
#else
	/* Reserved splash memory only; do not program power, DSI or clocks. */
	for (int i=0; i<3; ++i) {
		con_clear(i==0 ? RED : (i==1 ? GREEN : BLUE));
		con_str("OP3T", "DISPLAY TEST");
		__asm__ volatile("dsb sy" ::: "memory");
		delay_ms(2000);
	}
#endif
	psci_reset();
#endif
#if defined(ONEPLUS3T) && defined(OP3T_DISPLAY_BRINGUP)
	extern int op3t_display_bringup(void);
	if (op3t_display_bringup() == 0)
		con_disp_ready = 1;
#endif
	con_clear(0);
	con_str("SHIM", SHIM_NAME);
	con_skip();
	con_flush();
	/*
	 * Re-arm the watchdog for the kernel (bite WDT_SECS after this): a hang
	 * then ends in a warm reset that keeps RAM, so the kernel's early log
	 * in the pstore zone (xnu sweet_early.c) can be read from Android.
	 * WDT_SECS=0 (iOS root boots, log in the UFS ring): leave it off.
	 */
#if WDT_SECS
	plog_hex("watchdog re-armed, secs", WDT_SECS);
	wr32(APSS_WDT + WDT_BARK, WDT_SECS * 32768);
	wr32(APSS_WDT + WDT_BITE, WDT_SECS * 32768);
	wr32(APSS_WDT + WDT_RST, 1);
	wr32(APSS_WDT + WDT_EN, 1);
#endif
	/* The payload runs from _end up to the DT the ABL passed in x0; only
	 * fall back to the Pixel 1 address when x0 is not above us. */
	uintptr_t rd_end = dtb > (uintptr_t)_end ? dtb : TAGS_ADDR;
	const char *why = loader_boot_rd((uintptr_t)_end, rd_end);
	plog_str("LOADER: ");
	plog_str(why);
	plog_str("\n");
	con_str("LOADER", why);
	con_str("RESET", "in 15s");
	con_flush();
	delay_ms(15000);
	psci_reset();
}

void secondary_main(uint64_t idx)
{
	(void)idx;
}

void exc_handler(uint64_t slot, uint64_t *regs)
{
	(void)regs;
	plog_hex("EXC slot", slot);
	plog_hex("ESR", rsr("esr_el1"));
	plog_hex("FAR", rsr("far_el1"));
	plog_hex("ELR", rsr("elr_el1"));
	psci_reset();
}
