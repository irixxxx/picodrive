/*
 * PicoDrive 3DS platform code
 *
 * Video goes through the GPU: the emu (or menu) image in linear memory is
 * copied to a power-of-2 pitch (TextureCopy), converted to a tiled texture
 * (DisplayTransfer), drawn as a rotated and scaled quad to a render target,
 * which is then transfered to the top screen framebuffer. All of that runs
 * in the background while emulation continues in the other buffer.
 * The bottom screen shows the log.
 *
 * This work is licensed under the terms of MAME license.
 * See COPYING file in the top-level directory.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <3ds.h>

#include "../libpicofe/input.h"
#include "../libpicofe/plat.h"
#include "../libpicofe/menu.h"
#include "../libpicofe/3ds/in_3ds.h"
#include "../common/emu.h"
#include "../common/input_pico.h"
#include "../common/version.h"
#include "plat_3ds.h"

#include <pico/pico_int.h>

#define HOME_DIR "sdmc:/3ds/picodrive"

#define SCREEN_W 400
#define SCREEN_H 240
// emu image buffers, more than any area plat_video_set_size() can get
#define VBUF_W 512
#define VBUF_H 512
#define VBUF_SIZE (VBUF_W * VBUF_H * 2)
#define TEX_MAX_W 512
#define TEX_MAX_H 512
#define CMD_WORDS 0x400

// the rest goes to the normal heap
u32 __ctru_linear_heap_size = 8 * 1024 * 1024;

int ctr_can_drc;

extern const u8 vsh_shbin[];
extern const u32 vsh_shbin_size;

static DVLB_s *vsh_dvlb;
static shaderProgram_s vsh_prog;
static gxCmdQueue_s gx_queue;
static gxCmdEntry_s gx_entries[8];
static u32 *cmdbuf;
static float *vbuf;
static u16 *rt;        // 240x400 render target (vram)
static u16 *tex;       // the image as a texture (vram)
static u16 *staging;   // the image with a power-of-2 pitch (linear)
static u16 *vout_bufs[2]; // emu image (linear), double buffered as the
static int vout_buf_i;     // gpu reads it after plat_video_flip() returns
static u16 *menu_buf;  // g_menuscreen_ptr (linear)
static int in_menu, inited;
static unsigned int present_cnt;
static PrintConsole *log_con;
static u16 *log_hidden_buf; // the console draws here while hidden

static struct area { int w, h; } area; // emu image size
static int clear_buf_cnt, clear_stat_cnt;

static const int sound_rates[] = { 11025, 16000, 22050, 32000, 44100, 53000, -1 };

// key numbers are bits of hidKeysHeld(), see in_3ds.c
static const struct in_default_bind in_3ds_defbinds[] = {
	{ 6,  IN_BINDTYPE_PLAYER12, GBTN_UP },
	{ 7,  IN_BINDTYPE_PLAYER12, GBTN_DOWN },
	{ 5,  IN_BINDTYPE_PLAYER12, GBTN_LEFT },
	{ 4,  IN_BINDTYPE_PLAYER12, GBTN_RIGHT },
	{ 30, IN_BINDTYPE_PLAYER12, GBTN_UP },
	{ 31, IN_BINDTYPE_PLAYER12, GBTN_DOWN },
	{ 29, IN_BINDTYPE_PLAYER12, GBTN_LEFT },
	{ 28, IN_BINDTYPE_PLAYER12, GBTN_RIGHT },
	{ 11, IN_BINDTYPE_PLAYER12, GBTN_A },     // Y
	{ 1,  IN_BINDTYPE_PLAYER12, GBTN_B },     // B
	{ 0,  IN_BINDTYPE_PLAYER12, GBTN_C },     // A
	{ 9,  IN_BINDTYPE_PLAYER12, GBTN_X },     // L
	{ 10, IN_BINDTYPE_PLAYER12, GBTN_Y },     // X
	{ 8,  IN_BINDTYPE_PLAYER12, GBTN_Z },     // R
	{ 3,  IN_BINDTYPE_PLAYER12, GBTN_START },
	{ 2,  IN_BINDTYPE_PLAYER12, GBTN_MODE },  // Select
	{ 20, IN_BINDTYPE_EMU, PEVB_MENU },       // touch
	{ 14, IN_BINDTYPE_EMU, PEVB_STATE_SAVE }, // ZL
	{ 15, IN_BINDTYPE_EMU, PEVB_STATE_LOAD }, // ZR
	{ 0, 0, 0 }
};

/* ------------------------------------------------------------------------ */

// use a fixed dir for config, saves and such
__attribute__((constructor))
static void ctr_set_home_dir(void)
{
	mkdir("sdmc:/3ds", 0777);
	mkdir(HOME_DIR, 0777);
	chdir(HOME_DIR);
}

int plat_get_root_dir(char *dst, int len)
{
	return snprintf(dst, len, "%s/", HOME_DIR);
}

int plat_get_skin_dir(char *dst, int len)
{
	return snprintf(dst, len, "%s/skin/", HOME_DIR);
}

int plat_get_data_dir(char *dst, int len)
{
	return snprintf(dst, len, "sdmc:/");
}

int plat_parse_arg(int argc, char *argv[], int *x)
{
	return 1;
}

void plat_early_init(void)
{
}

void plat_update_volume(int has_changed, int is_up)
{
}

/* ------------------------------------------------------------------------ */
// dynarec support

void cache_flush_d_inval_i(void *start, void *end)
{
	// tuned for old3ds' 16k:16k cache
	if ((char *)end - (char *)start <= 2*1024)
		ctr_clear_cache_range(start, end);
	else
		ctr_clear_cache();
}

void *plat_mem_get_for_drc(size_t size)
{
	return NULL; // the static tcache
}

int plat_drc_jit_set_exec(void *ptr, size_t size)
{
	return plat_mem_set_exec(ptr, size);
}

void plat_drc_jit_protect(int writable)
{
}

/* ------------------------------------------------------------------------ */
// video

// avoid leaving garbage for later framebuffer users (see plat_finish)
static void clear_linear(void *p, size_t size)
{
	if (p == NULL)
		return;
	memset(p, 0, size);
	svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)p, size);
}

static void gx_wait(void)
{
	gxCmdQueueWait(&gx_queue, -1);
}

// gx queue finished (called from the gsp event thread)
static void ctr_gx_done(gxCmdQueue_s *queue)
{
	gfxScreenSwapBuffers(GFX_TOP, false);
}

static int pow2_ceil(int v, int min)
{
	int r = min;
	while (r < v)
		r <<= 1;
	return r;
}

static void texenv_setup(void)
{
	static const u16 regs[6] = { GPUREG_TEXENV0_SOURCE, GPUREG_TEXENV1_SOURCE,
		GPUREG_TEXENV2_SOURCE, GPUREG_TEXENV3_SOURCE, GPUREG_TEXENV4_SOURCE,
		GPUREG_TEXENV5_SOURCE };
	u32 p[5] = { 0, 0, GPU_REPLACE | (GPU_REPLACE << 16), 0, 0 };
	int i;

	// stage 0 outputs the texture, the rest pass it on
	for (i = 0; i < 6; i++) {
		u32 src = i == 0 ? GPU_TEXTURE0 : GPU_PREVIOUS;
		p[0] = src | (src << 16);
		GPUCMD_AddIncrementalWrites(regs[i], p, 5);
	}
}

static void set_vertex(float *v, float sx, float sy, float s, float t)
{
	// the top screen is 240x400 in portrait orientation, rotate
	v[0] = 1.0f - sy * (2.0f / SCREEN_H);
	v[1] = 1.0f - sx * (2.0f / SCREEN_W);
	v[2] = -0.5f;
	v[3] = 1.0f;
	v[4] = s;
	v[5] = t;
}

static void draw_tris(int first, int count)
{
	GPUCMD_AddMaskedWrite(GPUREG_PRIMITIVE_CONFIG, 2, GPU_TRIANGLES);
	GPUCMD_AddWrite(GPUREG_RESTART_PRIMITIVE, 1);
	GPUCMD_AddWrite(GPUREG_INDEXBUFFER_CONFIG, 0x80000000);
	GPUCMD_AddWrite(GPUREG_NUMVERTICES, count);
	GPUCMD_AddWrite(GPUREG_VERTEX_OFFSET, first);
	GPUCMD_AddMaskedWrite(GPUREG_GEOSTAGE_CONFIG2, 1, 1);
	GPUCMD_AddMaskedWrite(GPUREG_START_DRAW_FUNC0, 1, 0);
	GPUCMD_AddWrite(GPUREG_DRAWARRAYS, 1);
	GPUCMD_AddMaskedWrite(GPUREG_START_DRAW_FUNC0, 1, 1);
	GPUCMD_AddMaskedWrite(GPUREG_GEOSTAGE_CONFIG2, 1, 0);
	GPUCMD_AddWrite(GPUREG_VTX_FUNC, 1);
	GPUCMD_AddMaskedWrite(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
	GPUCMD_AddMaskedWrite(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
}

static void set_texture(const void *tex, int tw, int th, u32 fmt, int filter)
{
	u32 p[5];
	GPUCMD_AddWrite(GPUREG_TEXUNIT_CONFIG, BIT(12) | 1);
	p[0] = 0;
	p[1] = (tw << 16) | th;
	p[2] = GPU_TEXTURE_MAG_FILTER(filter) | GPU_TEXTURE_MIN_FILTER(filter) |
		GPU_TEXTURE_WRAP_S(GPU_CLAMP_TO_EDGE) | GPU_TEXTURE_WRAP_T(GPU_CLAMP_TO_EDGE);
	p[3] = 0;
	p[4] = osConvertVirtToPhys(tex) >> 3;
	GPUCMD_AddIncrementalWrites(GPUREG_TEXUNIT0_BORDER_COLOR, p, 5);
	GPUCMD_AddWrite(GPUREG_TEXUNIT0_TYPE, fmt);
	GPUCMD_AddMaskedWrite(GPUREG_TEXUNIT_CONFIG, 0x4, BIT(16)); // clear tex cache
}

// a quad (2 triangles) showing texture (s0, t0)-(s1, t1) at the x, y, w, h
// rectangle of the screen
static void set_quad(float *v, int x, int y, int w, int h,
	float s0, float t0, float s1, float t1)
{
	set_vertex(v +  0, x,     y,     s0, t0);
	set_vertex(v +  6, x + w, y,     s1, t0);
	set_vertex(v + 12, x,     y + h, s0, t1);
	set_vertex(v + 18, x + w, y,     s1, t0);
	set_vertex(v + 24, x,     y + h, s0, t1);
	set_vertex(v + 30, x + w, y + h, s1, t1);
}

// "Hide bottom screen log" option: the console keeps printing to an
// offscreen buffer, which is copied back when the option is turned off
static void update_log_visibility(int hide)
{
	size_t size = 320 * 240 * 2;
	u16 *bfb;

	if (log_con == NULL || hide == (log_hidden_buf != NULL))
		return;
	bfb = (u16 *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	if (hide) {
		if ((log_hidden_buf = malloc(size)) == NULL)
			return;
		memcpy(log_hidden_buf, bfb, size);
		log_con->frameBuffer = log_hidden_buf;
		memset(bfb, 0, size);
	}
	else {
		memcpy(bfb, log_hidden_buf, size);
		log_con->frameBuffer = bfb;
		free(log_hidden_buf);
		log_hidden_buf = NULL;
	}
	svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)bfb, size);
}

static void present_misc(void)
{
	update_log_visibility(!!(currentConfig.EmuOpt & EOPT_HIDE_LOG));
	// the log console on the bottom screen is drawn by the cpu
	if ((present_cnt++ & 15) == 0 && log_hidden_buf == NULL) {
		u16 bw, bh;
		void *bfb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &bw, &bh);
		svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)bfb, bw * bh * 2);
	}
}

// draw a w x h RGB565 image (stride_b bytes per line, a multiple of 16)
// scaled to the whole top screen
static void present(const void *src, int w, int h, int stride_b, int filter)
{
	u32 tr_flags = GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB565) |
		GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB565);
	int tw, th, w8, h8;
	u32 p[36], *buf, size;
	u16 *fb;

	if (!inited || w <= 0 || h <= 0)
		return;
	if (w > TEX_MAX_W) w = TEX_MAX_W;
	if (h > TEX_MAX_H) h = TEX_MAX_H;
	// texture copy goes in 16 byte units
	w8 = (w + 7) & ~7;
	h8 = (h + 7) & ~7;
	tw = pow2_ceil(w8, 64);
	th = pow2_ceil(h8, 64);

	// the previous frame must be done (cmdbuf, vbuf, staging, tex are reused)
	gx_wait();
	gxCmdQueueClear(&gx_queue);
	GX_BindQueue(&gx_queue);

	// (svc*ProcessDataCache are much cheaper than GSPGPU_FlushDataCache IPC)
	svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)src, stride_b * h8);
	if (stride_b != tw * 2) {
		GX_TextureCopy((u32 *)src, GX_BUFFER_DIM(w8 * 2 / 16, (stride_b - w8 * 2) / 16),
			(u32 *)staging, GX_BUFFER_DIM(w8 * 2 / 16, (tw - w8) * 2 / 16),
			w8 * 2 * h8, GX_TRANSFER_RAW_COPY(1));
		src = staging;
	}
	GX_DisplayTransfer((u32 *)src, GX_BUFFER_DIM(tw, h8), (u32 *)tex,
		GX_BUFFER_DIM(tw, h8), tr_flags | GX_TRANSFER_OUT_TILED(1));
	GX_MemoryFill((u32 *)rt, 0, (u32 *)(rt + SCREEN_W * SCREEN_H), BIT(0),
		NULL, 0, NULL, 0);

	// without GX_TRANSFER_FLIP_VERT the image ends up at the high end of t,
	// with t growing towards the image top
	set_quad(vbuf, 0, 0, SCREEN_W, SCREEN_H, 0.0f, (float)(th - h8 + h) / th,
		(float)w / tw, (float)(th - h8) / th);

	GPUCMD_SetBuffer(cmdbuf, CMD_WORDS, 0);
	// render target: 240 (screen height) x 400
	p[0] = 0;
	p[1] = osConvertVirtToPhys(rt) >> 3;
	p[2] = 0x01000000 | ((SCREEN_W - 1) << 12) | SCREEN_H;
	GPUCMD_AddIncrementalWrites(GPUREG_DEPTHBUFFER_LOC, p, 3);
	GPUCMD_AddWrite(GPUREG_RENDERBUF_DIM, p[2]);
	GPUCMD_AddWrite(GPUREG_DEPTHBUFFER_FORMAT, GPU_RB_DEPTH16);
	GPUCMD_AddWrite(GPUREG_COLORBUFFER_FORMAT, GPU_RB_RGB565 << 16);
	GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_BLOCK32, 0);
	p[0] = 0; // no color reads
	p[1] = 0xf; p[2] = p[3] = 0;
	GPUCMD_AddIncrementalWrites(GPUREG_COLORBUFFER_READ, p, 4);
	p[0] = f32tof24(SCREEN_H / 2.0f);
	p[1] = f32tof31(2.0f / SCREEN_H) << 1;
	p[2] = f32tof24(SCREEN_W / 2.0f);
	p[3] = f32tof31(2.0f / SCREEN_W) << 1;
	GPUCMD_AddIncrementalWrites(GPUREG_VIEWPORT_WIDTH, p, 4);
	GPUCMD_AddWrite(GPUREG_VIEWPORT_XY, 0);
	GPUCMD_AddWrite(GPUREG_SCISSORTEST_MODE, GPU_SCISSOR_DISABLE);
	GPUCMD_AddWrite(GPUREG_DEPTHMAP_ENABLE, 1);
	GPUCMD_AddWrite(GPUREG_DEPTHMAP_SCALE, f32tof24(-1.0f));
	GPUCMD_AddWrite(GPUREG_DEPTHMAP_OFFSET, f32tof24(0.0f));
	GPUCMD_AddWrite(GPUREG_FACECULLING_CONFIG, 0);
	GPUCMD_AddWrite(GPUREG_DEPTH_COLOR_MASK, 0x0f00 | (GPU_ALWAYS << 4));
	GPUCMD_AddWrite(GPUREG_STENCIL_TEST, 0);
	GPUCMD_AddWrite(GPUREG_STENCIL_OP, 0);
	GPUCMD_AddWrite(GPUREG_EARLYDEPTH_TEST1, 0);
	GPUCMD_AddWrite(GPUREG_EARLYDEPTH_TEST2, 0);
	GPUCMD_AddWrite(GPUREG_FRAGOP_ALPHA_TEST, 0);
	GPUCMD_AddWrite(GPUREG_COLOR_OPERATION, 0xe40000);
	GPUCMD_AddWrite(GPUREG_LOGIC_OP, GPU_LOGICOP_COPY);
	GPUCMD_AddWrite(GPUREG_LIGHTING_ENABLE0, 0);
	GPUCMD_AddWrite(GPUREG_LIGHTING_ENABLE1, 1);
	GPUCMD_AddWrite(GPUREG_TEXENV_UPDATE_BUFFER, 0);

	shaderProgramUse(&vsh_prog);

	// v0: 4 floats, v1: 2 floats, one 24 byte buffer
	p[0] = GPU_ATTRIBFMT(0, 4, GPU_FLOAT) | GPU_ATTRIBFMT(1, 2, GPU_FLOAT);
	p[1] = (2 - 1) << 28;
	GPUCMD_AddIncrementalWrites(GPUREG_ATTRIBBUFFERS_FORMAT_LOW, p, 2);
	GPUCMD_AddMaskedWrite(GPUREG_VSH_INPUTBUFFER_CONFIG, 0xb, 0xa0000000 | (2 - 1));
	GPUCMD_AddWrite(GPUREG_VSH_NUM_ATTR, 2 - 1);
	p[0] = 0x10; p[1] = 0;
	GPUCMD_AddIncrementalWrites(GPUREG_VSH_ATTRIBUTES_PERMUTATION_LOW, p, 2);
	GPUCMD_AddWrite(GPUREG_ATTRIBBUFFERS_LOC, osConvertVirtToPhys(vbuf) >> 3);
	memset(p, 0, sizeof(p));
	p[1] = 0x10;
	p[2] = ((6 * sizeof(float)) << 16) | (2 << 28);
	GPUCMD_AddIncrementalWrites(GPUREG_ATTRIBBUFFER0_OFFSET, p, 36);

	set_texture(tex, tw, th, GPU_RGB565, filter ? GPU_LINEAR : GPU_NEAREST);
	texenv_setup();
	draw_tris(0, 6);

	GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_FLUSH, 1);
	GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_INVALIDATE, 1);
	GPUCMD_Split(&buf, &size);
	// vbuf follows cmdbuf
	svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)buf,
		(u8 *)(vbuf + 36) - (u8 *)buf);
	GX_ProcessCommandList(buf, size * 4, 0);

	fb = (u16 *)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
	GX_DisplayTransfer((u32 *)rt, GX_BUFFER_DIM(SCREEN_H, SCREEN_W), (u32 *)fb,
		GX_BUFFER_DIM(SCREEN_H, SCREEN_W), tr_flags);

	// runs in the background, ctr_gx_done() swaps the framebuffers
	GX_BindQueue(NULL);
	gxCmdQueueRun(&gx_queue);
	present_misc();
}

static void set_screen_buffer(int i)
{
	vout_buf_i = i;
	g_screen_ptr = vout_bufs[i];
}

void plat_video_set_size(int w, int h)
{
	if (w <= 320 && h <= 240) {
		// scale to the screen, but mind the aspect ratio (scaled to 4:3)
		w = (w * 3 * SCREEN_W / SCREEN_H) / 4 & ~1;
	}
	if (w > VBUF_W) w = VBUF_W;
	if (h > VBUF_H) h = VBUF_H;

	if (area.w != w || area.h != h) {
		area = (struct area) { w, h };
		g_screen_width = w;
		g_screen_height = h;
		// present() wants 16 byte aligned lines
		g_screen_ppitch = (w + 7) & ~7;
	}
}

void plat_video_set_shadow(int w, int h)
{
	g_screen_width = w;
	g_screen_height = h;
	g_screen_ppitch = (w + 7) & ~7;
}

void plat_video_flip(void)
{
	present(g_screen_ptr, area.w, area.h, g_screen_ppitch * 2,
		currentConfig.filter);

	// the gpu reads this one in the background, render to the other
	set_screen_buffer(vout_buf_i ^ 1);
	plat_video_set_buffer(g_screen_ptr);

	if (clear_buf_cnt) {
		memset(g_screen_ptr, 0, VBUF_SIZE);
		clear_buf_cnt--;
	}
	if (clear_stat_cnt) {
		u16 *d = (u16 *)g_screen_ptr + g_screen_ppitch * (g_screen_height - 8);
		memset(d, 0, g_screen_ppitch * 8 * 2);
		clear_stat_cnt--;
	}
}

void plat_video_wait_vsync(void)
{
	gspWaitForVBlank();
}

void plat_video_clear_status(void)
{
	clear_stat_cnt = 2; // in both buffers
}

void plat_video_clear_buffers(void)
{
	memset(g_screen_ptr, 0, VBUF_SIZE);
	clear_buf_cnt = 1; // the other one, after the gpu is done with it
}

void plat_video_loop_prepare(void)
{
	// take over any new vout settings
	area = (struct area) { 0, 0 };
	plat_video_set_size(320, 240);
	plat_video_set_buffer(g_screen_ptr);
}

void plat_video_menu_update(void)
{
}

void plat_video_menu_enter(int is_rom_loaded)
{
	in_menu = 1;
}

void plat_video_menu_begin(void)
{
	// the gpu may still be reading the last one
	gx_wait();
	g_menuscreen_ptr = menu_buf;
}

void plat_video_menu_end(void)
{
	present(menu_buf, g_menuscreen_w, g_menuscreen_h, g_menuscreen_pp * 2, 0);
}

void plat_video_menu_leave(void)
{
	in_menu = 0;
}

void plat_show_cursor(int on)
{
}

int plat_grab_cursor(int on)
{
	return 0;
}

int plat_has_wm(void)
{
	return 0;
}

void plat_set_window(int w, int h)
{
}

/* ------------------------------------------------------------------------ */

// called on every input poll
static int ctr_poll(void)
{
	static int quitting;

	if (aptMainLoop())
		return 1;
	if (!quitting) {
		quitting = 1;
		// the menu has no quit, just leave (atexit does the rest)
		if (in_menu) {
			emu_finish();
			exit(0);
		}
		engineState = PGS_Quit;
	}
	return 0;
}

static void ctr_detect(void)
{
	bool is_new3ds = false;
	s64 version = 0;

	APT_CheckNew3DS(&is_new3ds);
	if (is_new3ds)
		osSetSpeedupEnable(true);

	// assume Luma3DS allows the custom svcs to 3dsx homebrew
	if (R_SUCCEEDED(svcGetSystemInfo(&version, 0x10000, 0)))
		ctr_can_drc = 1;

	printf("PicoDrive " VERSION ", %s3DS, Luma3DS %d.%d (%s)\n",
		is_new3ds ? "new " : "",
		(int)GET_VERSION_MAJOR(version), (int)GET_VERSION_MINOR(version),
		ctr_can_drc ? "dynarec ok" : "no dynarec");
}

void plat_init(void)
{
	gfxInit(GSP_RGB565_OES, GSP_RGB565_OES, false);
	gfxSet3D(false);
	log_con = consoleInit(GFX_BOTTOM, NULL);
	ctr_detect();

	cmdbuf = linearAlloc(CMD_WORDS * 4 + 36 * sizeof(float));
	vbuf = (float *)(cmdbuf + CMD_WORDS);
	staging = linearAlloc(TEX_MAX_W * TEX_MAX_H * 2);
	vout_bufs[0] = linearAlloc(VBUF_SIZE);
	vout_bufs[1] = linearAlloc(VBUF_SIZE);
	menu_buf = linearAlloc(SCREEN_W * (SCREEN_H + 8) * 2);
	rt = vramAlloc(SCREEN_W * SCREEN_H * 2);
	tex = vramAlloc(TEX_MAX_W * TEX_MAX_H * 2);
	g_menubg_ptr = calloc(1, SCREEN_W * SCREEN_H * 2);
	if (!cmdbuf || !staging || !vout_bufs[0] || !vout_bufs[1] || !menu_buf
	    || !rt || !tex || !g_menubg_ptr) {
		fprintf(stderr, "OOM\n");
		exit(1);
	}
	memset(vout_bufs[0], 0, VBUF_SIZE);
	memset(vout_bufs[1], 0, VBUF_SIZE);
	memset(menu_buf, 0, SCREEN_W * (SCREEN_H + 8) * 2);

	vsh_dvlb = DVLB_ParseFile((u32 *)vsh_shbin, vsh_shbin_size);
	shaderProgramInit(&vsh_prog);
	shaderProgramSetVsh(&vsh_prog, &vsh_dvlb->DVLE[0]);
	gx_queue.entries = gx_entries;
	gx_queue.maxEntries = sizeof(gx_entries) / sizeof(gx_entries[0]);
	gxCmdQueueSetCallback(&gx_queue, ctr_gx_done, NULL);
	inited = 1;

	g_menuscreen_w = g_menuscreen_pp = SCREEN_W;
	g_menuscreen_h = SCREEN_H;
	g_menuscreen_ptr = menu_buf;
	in_menu = 1;

	g_screen_width = 320;
	g_screen_height = 240;
	g_screen_ppitch = 320;
	set_screen_buffer(0);

	in_3ds_poll_cb = ctr_poll;
	in_3ds_init(in_3ds_defbinds);
	in_probe();

	plat_target.sound_rates = sound_rates;
	// the rom browser's start dir until a rom is loaded (else it gets an
	// empty path, which the 3DS opens as the current dir)
	plat_get_data_dir(rom_fname_loaded, sizeof(rom_fname_loaded));
	ctr_menu_init();
	atexit(plat_finish);
}

void plat_finish(void)
{
	int i;

	if (!inited)
		return;
	inited = 0;
	gx_wait();

	// whatever runs next may get our freed linear
	// memory as uninitialized framebuffers, so clear it all
	for (i = 0; i < 2; i++) {
		u16 w, h;
		u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
		clear_linear(fb, w * h * 2);
		gfxScreenSwapBuffers(GFX_TOP, false);
		gspWaitForVBlank();
	}
	clear_linear(staging, TEX_MAX_W * TEX_MAX_H * 2);
	clear_linear(vout_bufs[0], VBUF_SIZE);
	clear_linear(vout_bufs[1], VBUF_SIZE);
	clear_linear(menu_buf, SCREEN_W * (SCREEN_H + 8) * 2);

	shaderProgramFree(&vsh_prog);
	DVLB_Free(vsh_dvlb);
	vramFree(tex);
	vramFree(rt);
	linearFree(menu_buf);
	linearFree(vout_bufs[1]);
	linearFree(vout_bufs[0]);
	linearFree(staging);
	linearFree(cmdbuf);
	free(g_menubg_ptr);
	g_menubg_ptr = NULL;
	update_log_visibility(0);
	log_con = NULL;
	irrstExit();
	gfxExit();
}
