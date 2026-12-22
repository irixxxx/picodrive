// 3DS specific menu options, included by menu_pico.c

static const char *men_scaling_opts[] = { "OFF", "software", "hardware", NULL };
static const char *men_filter_opts[] = { "nearest", "smoother", "bilinear 1", "bilinear 2", NULL };

static const char h_scale[] = "hardware: 4:3 to the screen height";
static const char h_stype[] = "Scaler algorithm for software scaling,\n"
			      "other than nearest is bilinear for hardware";

#define MENU_OPTIONS_GFX \
	mee_enum_h    ("Horizontal scaling",     MA_OPT_SCALING, currentConfig.scaling, men_scaling_opts, h_scale), \
	mee_enum_h    ("Vertical scaling",       MA_OPT_VSCALING, currentConfig.vscaling, men_scaling_opts, h_scale), \
	mee_enum_h    ("Scaler type",            MA_OPT3_FILTERING, currentConfig.filter, men_filter_opts, h_stype), \
	mee_onoff     ("Wait for vsync",         MA_OPT3_VSYNC,     currentConfig.EmuOpt, EOPT_VSYNC), \
	mee_onoff     ("Hide bottom screen log", MA_OPT3_HIDE_LOG,  currentConfig.EmuOpt, EOPT_HIDE_LOG), \

#define MENU_OPTIONS_ADV

static menu_entry e_menu_keyconfig[];

void ctr_menu_init(void)
{
	me_enable(e_menu_keyconfig, MA_CTRL_DEADZONE, 0);
}
