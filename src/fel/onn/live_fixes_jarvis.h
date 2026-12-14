/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <linux/utsname.h>

#define DVFEL_BOARD "SC2 (jarvis)"

/* Stock jarvis firmware 16202347 (URO4.260304.092). */
static const struct {
	unsigned int src_fmt_off, vf_pts_off, v4l_flag_off;
} jarvis_layout = {
	.src_fmt_off = 0x6c0,
	.vf_pts_off = 0x30,
	.v4l_flag_off = 0x1158,
};

static const typeof(jarvis_layout) *const fw = &jarvis_layout;
static u8 *jarvis_enable_fel, *jarvis_enable_mel;
static u8 jarvis_saved_fel, jarvis_saved_mel;
static bool fix_session;
static u64 dvreg_writes;
static struct kprobe jarvis_residual_probe;
static bool jarvis_residual_registered;
static unsigned long jarvis_residual_frames;
static struct kprobe jarvis_el_gate, jarvis_multi_gate;
static struct kretprobe jarvis_blend_probe;
static unsigned long jarvis_video_peeks, jarvis_blend_fixes;
static struct kprobe jarvis_canvas_probe;
static unsigned long jarvis_canvas_caller;
static unsigned long jarvis_canvas_fixes;

/* Core1A register addresses and the SC2 VD2-to-EL bypass bit. */
#define JARVIS_CORE1A_CONFIG 0x01000001
#define JARVIS_CORE1A_COMMIT 0x01000003
#define JARVIS_CORE1A_MODE   0x01000032
#define JARVIS_CORE1A_SWAP   0x010000f3
#define JARVIS_PATH_CTRL    0x1a0c

static unsigned long jarvis_core1a, jarvis_core1a_end;
static u32 (*jarvis_read_reg)(u32);
static int (*jarvis_vsync_write)(u32, u32);
static int (*jarvis_vsync_bits)(u32, u32, u32, u32);
static void (*jarvis_write_now)(u32, u32);
static int (*jarvis_bits_now)(u32, u32, u32, u32);
static struct kprobe jarvis_core_probe;
static unsigned int jarvis_el_scale;
static u32 jarvis_stock_mode = 1;
static int jarvis_live_mode = -1;
static u32 jarvis_stock_bypass;
static bool jarvis_path_forced;
static bool jarvis_mode_forced;
static unsigned long jarvis_composer_frames, jarvis_mode_writes;

static void jarvis_pair_geometry(const struct vframe_s *bl, const struct vframe_s *el)
{
	unsigned int scale = 0;

	/* Stock starts with half-size and clears it when the paired widths match. */
	BUILD_BUG_ON(offsetof(struct vframe_s, width) != 0x16c);
	if (el) {
		unsigned int bl_width = bl->type & VIDTYPE_COMPRESS ? bl->compWidth : bl->width;
		unsigned int el_width = el->type & VIDTYPE_COMPRESS ? el->compWidth : el->width;

		scale = bl_width && bl_width == el_width ? 1 : 2;
		pr_debug_once("dvfel: SC2 pair widths BL %u/%u EL %u/%u (scale %u)\n",
			      bl->width, bl->compWidth, el->width, el->compWidth, scale);
	}
	WRITE_ONCE(jarvis_el_scale, scale);
}

static unsigned long jarvis_lookup(const char *name)
{
	struct kprobe probe = { .symbol_name = name };
	unsigned long address;

	if (register_kprobe(&probe))
		return 0;
	address = (unsigned long)probe.addr;
	unregister_kprobe(&probe);
	return address;
}

static int jarvis_video_pre(struct kprobe *probe, struct pt_regs *regs)
{
	struct vframe_s *bl = (struct vframe_s *)regs->regs[19];

	/* Allow the stock lookup to hand its own EL frame to VD2. Let a lookup
	 * miss publish NULL as usual, including when the active BL has no pair.
	 */
	if (READ_ONCE(fix_session) && READ_ONCE(g.active) && bl &&
	    bl == READ_ONCE(g.bl_vf)) {
		regs->regs[8] = 0;
		if (probe == &jarvis_multi_gate)
			jarvis_video_peeks++;
	}
	return 0;
}

static int jarvis_blend_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct vframe_s *bl = (struct vframe_s *)regs->regs[0];

	/* Stock asks dvbldec whether to suppress standalone VD2 blending. This
	 * player feeds BL through the normal Android video provider instead.
	 */
	return !(READ_ONCE(fix_session) && READ_ONCE(g.active) &&
		 READ_ONCE(g.bl_found) && bl && bl == READ_ONCE(g.bl_vf));
}

static int jarvis_blend_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	if (!regs->regs[0]) {
		regs->regs[0] = 1;
		jarvis_blend_fixes++;
	}
	return 0;
}

static int jarvis_canvas_pre(struct kprobe *probe, struct pt_regs *regs)
{
	u8 *base = (u8 *)regs->regs[0];
	u8 *enhancement;
	u8 base_id, enhancement_id;

	if (regs->regs[30] != jarvis_canvas_caller || !base || !regs->regs[1] ||
	    !READ_ONCE(fix_session) || !READ_ONCE(g.active))
		return 0;

	/* Keep the base frame parameters, but use VD2's canvas and memory
	 * interface for the enhancement picture. The stock SC2 call uses VD1.
	 */
	enhancement = base + 0x1040;
	if (!copy_from_kernel_nofault(&base_id, base, sizeof(base_id)) &&
	    !copy_from_kernel_nofault(&enhancement_id, enhancement, sizeof(enhancement_id)) &&
	    base_id == 0 && enhancement_id == 1) {
		regs->regs[0] = (unsigned long)enhancement;
		jarvis_canvas_fixes++;
	}
	return 0;
}

static int jarvis_canvas_init(void)
{
	static const u32 swap_call[] = {
		0x90008860, 0x911c6000, 0x90008863, 0x9113d063,
		0xaa1303e1, 0x52804b04, 0xf9414c02, 0x94007eda,
	};
	unsigned long swap = jarvis_lookup("dvel_swap_frame");
	unsigned long canvas = jarvis_lookup("set_layer_display_canvas");
	u32 actual[ARRAY_SIZE(swap_call)];

	if (!swap || canvas != swap + 0x1fc14 ||
	    copy_from_kernel_nofault(actual, (void *)(swap + 0x90), sizeof(actual)) ||
	    memcmp(actual, swap_call, sizeof(actual))) {
		pr_err("dvfel: SC2 enhancement canvas call does not match stock build 16202347\n");
		return -ENODEV;
	}

	jarvis_canvas_caller = swap + 0xb0;
	jarvis_canvas_probe.addr = (kprobe_opcode_t *)canvas;
	jarvis_canvas_probe.pre_handler = jarvis_canvas_pre;
	return register_kprobe(&jarvis_canvas_probe);
}

static int jarvis_video_init(void)
{
	static const u32 expected[] = {
		0x3944d108, 0x34000068, 0x9404d310, 0x36000100,
		0xf0008ac8, 0x39567108, 0x350000a8, 0xaa1303e0,
		0x94049157, 0xd0008908, 0xf901e100,
	};
	static const u32 blend_entry[] = { 0xf800865e, 0xd10143ff, 0xf0007d28, 0xf90023f3 };
	unsigned long toggle = jarvis_lookup("dv_toggle_frame");
	unsigned long blend = jarvis_lookup("has_enhanced_layer");
	u32 actual[ARRAY_SIZE(expected)];
	int ret;

	/* The two branches skip amdv_vf_peek_el when EL is disabled or when
	 * the TV stack is in multi-DV mode (the factory SC2 configuration).
	 */
	if (!toggle || copy_from_kernel_nofault(actual, (void *)(toggle + 0x38), sizeof(actual)) ||
	    memcmp(actual, expected, sizeof(actual)) || !blend ||
	    copy_from_kernel_nofault(actual, (void *)blend, sizeof(blend_entry)) ||
	    memcmp(actual, blend_entry, sizeof(blend_entry))) {
		pr_err("dvfel: SC2 video EL gates do not match stock build 16202347\n");
		return -ENODEV;
	}

	jarvis_el_gate.addr = (kprobe_opcode_t *)(toggle + 0x3c);
	jarvis_el_gate.pre_handler = jarvis_video_pre;
	jarvis_multi_gate.addr = (kprobe_opcode_t *)(toggle + 0x50);
	jarvis_multi_gate.pre_handler = jarvis_video_pre;
	ret = register_kprobe(&jarvis_el_gate);
	if (ret)
		return ret;
	ret = register_kprobe(&jarvis_multi_gate);
	if (!ret) {
		jarvis_blend_probe.kp.addr = (kprobe_opcode_t *)blend;
		jarvis_blend_probe.entry_handler = jarvis_blend_entry;
		jarvis_blend_probe.handler = jarvis_blend_ret;
		jarvis_blend_probe.maxactive = 8;
		ret = register_kretprobe(&jarvis_blend_probe);
		if (!ret) {
			ret = jarvis_canvas_init();
			if (!ret)
				return 0;
			unregister_kretprobe(&jarvis_blend_probe);
		}
		unregister_kprobe(&jarvis_multi_gate);
	}
	unregister_kprobe(&jarvis_el_gate);
	return ret;
}

static void jarvis_apply_composer(bool paired)
{
	u32 mode = paired ? 0 : READ_ONCE(jarvis_stock_mode);

	/* The mode is latched by the core commit. A full write is needed. */
	if ((paired || jarvis_mode_forced) && READ_ONCE(jarvis_live_mode) != mode) {
		jarvis_vsync_write(JARVIS_CORE1A_MODE, mode);
		WRITE_ONCE(jarvis_live_mode, mode);
		jarvis_mode_forced = paired;
		jarvis_mode_writes++;
	}
	if (paired != jarvis_path_forced) {
		jarvis_vsync_bits(JARVIS_PATH_CTRL, paired ? 0 : jarvis_stock_bypass, 1, 1);
		jarvis_path_forced = paired;
	}
}

static int jarvis_core_pre(struct kprobe *probe, struct pt_regs *regs)
{
	unsigned long caller = regs->regs[30];
	u32 reg = regs->regs[0], value = regs->regs[1];
	unsigned int scale = READ_ONCE(jarvis_el_scale);
	bool paired;

	if (caller <= jarvis_core1a || caller >= jarvis_core1a_end)
		return 0;
	dvreg_writes++;
	paired = READ_ONCE(fix_session) && READ_ONCE(g.active) &&
		 READ_ONCE(g.bl_found) && scale;
	if (reg == JARVIS_CORE1A_MODE) {
		WRITE_ONCE(jarvis_stock_mode, value);
		if (paired && value == 1) {
			regs->regs[1] = 0;
			jarvis_mode_forced = true;
			jarvis_mode_writes++;
		} else {
			jarvis_mode_forced = false;
		}
		WRITE_ONCE(jarvis_live_mode, regs->regs[1]);
	} else if (READ_ONCE(fix_session) && reg == JARVIS_CORE1A_COMMIT && value == 1) {
		jarvis_apply_composer(paired);
	} else if (reg == JARVIS_CORE1A_CONFIG && paired) {
		regs->regs[1] = (value & ~BIT(3)) | (scale == 2 ? BIT(3) : 0);
	} else if (reg == JARVIS_CORE1A_SWAP && paired && (value & BIT(0))) {
		regs->regs[1] = (value & ~0x36U) | BIT(1) | (scale == 2 ? 0x34 : 0);
		jarvis_composer_frames++;
	}
	return 0;
}

static int jarvis_composer_init(void)
{
	static const u32 core1a_entry[] = { 0xf800865e, 0xd10283ff, 0xd00073c8, 0x710000bf };
	unsigned long vsync_write, vsync_bits, read_reg, write_now, bits_now;
	u32 actual[ARRAY_SIZE(core1a_entry)];

	jarvis_core1a = jarvis_lookup("dv_core1a_set");
	jarvis_core1a_end = jarvis_lookup("dv_core1b_set");
	vsync_write = jarvis_lookup("VSYNC_WR_DV_REG");
	vsync_bits = jarvis_lookup("VSYNC_WR_DV_REG_BITS");
	read_reg = jarvis_lookup("READ_VPP_DV_REG");
	write_now = jarvis_lookup("WRITE_VPP_DV_REG");
	bits_now = jarvis_lookup("WRITE_VPP_DV_REG_BITS");
	if (!jarvis_core1a || jarvis_core1a_end != jarvis_core1a + 0xe40 ||
	    !vsync_write || vsync_bits != vsync_write + 0x90 || read_reg != vsync_write + 0x150 ||
	    write_now != vsync_write + 0x184 || bits_now != vsync_write + 0x1cc ||
	    copy_from_kernel_nofault(actual, (void *)jarvis_core1a, sizeof(actual)) ||
	    memcmp(actual, core1a_entry, sizeof(actual))) {
		pr_err("dvfel: SC2 Core1A layout does not match stock build 16202347\n");
		return -ENODEV;
	}

	jarvis_read_reg = (void *)read_reg;
	jarvis_vsync_write = (void *)vsync_write;
	jarvis_vsync_bits = (void *)vsync_bits;
	jarvis_write_now = (void *)write_now;
	jarvis_bits_now = (void *)bits_now;
	jarvis_core_probe.symbol_name = "VSYNC_WR_DV_REG";
	jarvis_core_probe.pre_handler = jarvis_core_pre;
	return register_kprobe(&jarvis_core_probe);
}

/* The two stock loads are adrp/ldrb pairs. Verify both instructions before
 * resolving the address so a different build cannot write to unrelated data.
 */
static u8 *jarvis_flag(const char *symbol, unsigned int offset, u32 adrp, u32 ldrb)
{
	struct kprobe probe = { .symbol_name = symbol };
	unsigned long pc, page;
	u32 insns[2];
	s64 page_delta;

	if (register_kprobe(&probe))
		return NULL;
	pc = (unsigned long)probe.addr + offset;
	unregister_kprobe(&probe);
	if (copy_from_kernel_nofault(insns, (void *)pc, sizeof(insns)) ||
	    insns[0] != adrp || insns[1] != ldrb)
		return NULL;

	page_delta = sign_extend64(((adrp >> 29) & 3) |
				  (((adrp >> 5) & 0x7ffff) << 2), 20);
	page = (pc & ~0xfffUL) + page_delta * 4096;
	return (u8 *)(page + ((ldrb >> 10) & 0xfff));
}

static int jarvis_residual_pre(struct kprobe *probe, struct pt_regs *regs)
{
	/* Fall through the verified residual branch only for a paired FEL frame. */
	if (READ_ONCE(fix_session) && READ_ONCE(g.active) && READ_ONCE(g.bl_found) &&
	    !(u32)regs->regs[8]) {
		regs->regs[8] = 1;
		jarvis_residual_frames++;
	}
	return 0;
}

static int jarvis_residual_init(void)
{
	/* In SC2 STB 2.6, commit_reg+0x928 branches to the -2 return for FEL
	 * residual data. This is the SC2 counterpart of the S7D residual check.
	 */
	static const u32 expected[] = {
		0x52802411, 0xf9402508, 0x39527508, 0x34004c88, 0x5280002e,
	};
	static const u32 expected_error[] = { 0x12800036, 0x140002b7 };
	struct kprobe entry = { .symbol_name = "dovi_sc2_5_15_stb26:commit_reg" };
	u32 actual[ARRAY_SIZE(expected)], error[ARRAY_SIZE(expected_error)];
	u8 *base;
	int ret;

	ret = register_kprobe(&entry);
	if (ret)
		return ret;
	base = (u8 *)entry.addr;
	unregister_kprobe(&entry);
	if (copy_from_kernel_nofault(actual, base + 0x91c, sizeof(actual)) ||
	    copy_from_kernel_nofault(error, base + 0x12b8, sizeof(error)) ||
	    memcmp(actual, expected, sizeof(actual)) ||
	    memcmp(error, expected_error, sizeof(error))) {
		pr_err("dvfel: SC2 Dolby residual check does not match stock build 16202347\n");
		return -EINVAL;
	}
	jarvis_residual_probe.addr = (kprobe_opcode_t *)(base + 0x928);
	jarvis_residual_probe.pre_handler = jarvis_residual_pre;
	ret = register_kprobe(&jarvis_residual_probe);
	if (!ret)
		jarvis_residual_registered = true;
	return ret;
}

static int fixes_init(void)
{
	int ret;

	if (strcmp(init_uts_ns.name.release, "5.15.196-android14-11-gf2aa4cc3e893"))
		return -ENODEV;
	jarvis_enable_fel = jarvis_flag("is_dovi_dual_layer_frame", 0x2c,
				       0xd00081a8, 0x39755108);
	jarvis_enable_mel = jarvis_flag("amdv_parse_metadata_v2_stb", 0x1168,
				       0xf0008168, 0x394f2108);
	if (!jarvis_enable_fel || !jarvis_enable_mel) {
		pr_err("dvfel: SC2 firmware does not match jarvis build 16202347\n");
		return -ENODEV;
	}
	ret = jarvis_composer_init();
	if (ret)
		return ret;
	ret = jarvis_residual_init();
	if (ret)
		goto remove_composer;
	ret = jarvis_video_init();
	if (!ret)
		return 0;
	unregister_kprobe(&jarvis_residual_probe);
	jarvis_residual_registered = false;
remove_composer:
	unregister_kprobe(&jarvis_core_probe);
	return ret;
}

static void fixes_start(void)
{
	jarvis_saved_fel = READ_ONCE(*jarvis_enable_fel);
	jarvis_saved_mel = READ_ONCE(*jarvis_enable_mel);
	jarvis_stock_bypass = (jarvis_read_reg(JARVIS_PATH_CTRL) >> 1) & 1;
	WRITE_ONCE(jarvis_el_scale, 0);
	WRITE_ONCE(*jarvis_enable_fel, 1);
	WRITE_ONCE(*jarvis_enable_mel, 1);
	WRITE_ONCE(fix_session, true);
}

static void fixes_stop(void)
{
	WRITE_ONCE(fix_session, false);
	if (jarvis_path_forced) {
		jarvis_bits_now(JARVIS_PATH_CTRL, jarvis_stock_bypass, 1, 1);
		jarvis_path_forced = false;
	}
	if (jarvis_mode_forced) {
		jarvis_write_now(JARVIS_CORE1A_MODE, jarvis_stock_mode);
		WRITE_ONCE(jarvis_live_mode, jarvis_stock_mode);
		jarvis_mode_forced = false;
	}
	WRITE_ONCE(*jarvis_enable_mel, jarvis_saved_mel);
	WRITE_ONCE(*jarvis_enable_fel, jarvis_saved_fel);
}

static void fixes_exit(void)
{
	if (READ_ONCE(fix_session))
		fixes_stop();
	if (jarvis_residual_registered) {
		unregister_kprobe(&jarvis_canvas_probe);
		unregister_kretprobe(&jarvis_blend_probe);
		unregister_kprobe(&jarvis_multi_gate);
		unregister_kprobe(&jarvis_el_gate);
		unregister_kprobe(&jarvis_residual_probe);
		unregister_kprobe(&jarvis_core_probe);
		jarvis_residual_registered = false;
	}
}
