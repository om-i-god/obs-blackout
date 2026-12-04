/* bo_host_test — loads Blackout + OBS's image source into the real libobs, headless, with a throwaway
 * config dir; renders a test pattern (with a transparent hole) through the filter and checks pixels:
 * untouched when visible, black with alpha kept when faded, transparent with fade_alpha, part-way
 * mid-fade, the per-filter hotkey toggles both ways, and a saved "faded" state reopens visible.
 *
 *   bo_host_test <blackout.plugin | blackout.dll> <out_dir> <image>
 * macOS uses /Applications/OBS.app. Windows: run from OBS's bin/64bit with OBS_ROOT=<obs dir> and
 * BO_DATA=<staged data dir>. */
#include <obs.h>
#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define OBS_APP "/Applications/OBS.app/Contents"

static int W = 320, H = 180;
static int fails;
static int effect_failed;

static void log_handler(int lvl, const char *fmt, va_list args, void *p)
{
	(void)p;
	char buf[4096];
	vsnprintf(buf, sizeof(buf), fmt, args);
	if (strstr(buf, "[blackout] could not load") || strstr(buf, "blackout.effect"))
		effect_failed = 1;
	if (lvl <= LOG_WARNING || strstr(buf, "blackout") || getenv("BO_VERBOSE"))
		printf("%s\n", buf);
}

#define CHECK(c, msg)                              \
	do {                                       \
		if (!(c)) {                        \
			printf("FAIL: %s\n", msg); \
			fails++;                   \
		} else {                           \
			printf("ok: %s\n", msg);   \
		}                                  \
	} while (0)

static int snap(obs_source_t *src, const char *out, const char *name, uint8_t *pxout)
{
	int ok = 0;
	obs_enter_graphics();
	gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_stagesurf_t *stage = gs_stagesurface_create(W, H, GS_RGBA);
	if (gs_texrender_begin(tr, W, H)) {
		struct vec4 clear;
		vec4_zero(&clear);
		gs_clear(GS_CLEAR_COLOR, &clear, 0, 0);
		gs_ortho(0, (float)W, 0, (float)H, -100, 100);
		obs_source_video_render(src);
		gs_texrender_end(tr);
		gs_stage_texture(stage, gs_texrender_get_texture(tr));
		uint8_t *data;
		uint32_t ls;
		if (gs_stagesurface_map(stage, &data, &ls)) {
			char path[1200];
			snprintf(path, sizeof(path), "%s/%s.ppm", out, name);
			FILE *f = fopen(path, "wb");
			if (f)
				fprintf(f, "P6\n%d %d\n255\n", W, H);
			for (int y = 0; y < H; y++) {
				memcpy(pxout + y * W * 4, data + y * ls, W * 4);
				if (f)
					for (int x = 0; x < W; x++)
						fwrite(data + y * ls + x * 4, 1, 3, f);
			}
			if (f)
				fclose(f);
			ok = 1;
			gs_stagesurface_unmap(stage);
		}
	}
	gs_stagesurface_destroy(stage);
	gs_texrender_destroy(tr);
	obs_leave_graphics();
	return ok;
}

static const uint8_t *at(const uint8_t *px, double fx, double fy)
{
	int x = (int)(fx * (W - 1)), y = (int)(fy * (H - 1));
	return px + (y * W + x) * 4;
}

static int lum(const uint8_t *p)
{
	return p[0] + p[1] + p[2];
}

static void set(obs_source_t *flt, const char *key, double v, int is_bool)
{
	obs_data_t *st = obs_data_create();
	if (is_bool)
		obs_data_set_bool(st, key, v != 0);
	else
		obs_data_set_double(st, key, v);
	obs_source_update(flt, st);
	obs_data_release(st);
}

static bool get_faded(obs_source_t *flt)
{
	obs_data_t *st = obs_source_get_settings(flt);
	bool b = obs_data_get_bool(st, "faded");
	obs_data_release(st);
	return b;
}

struct find_hk {
	obs_source_t *parent;
	const char *name;
	obs_hotkey_id id;
	char desc[256];
};

static bool find_cb(void *data, obs_hotkey_id id, obs_hotkey_t *key)
{
	struct find_hk *h = data;
	if (strcmp(obs_hotkey_get_name(key), h->name) != 0 ||
	    obs_hotkey_get_registerer_type(key) != OBS_HOTKEY_REGISTERER_SOURCE)
		return true;
	if (!obs_weak_source_references_source(obs_hotkey_get_registerer(key), h->parent))
		return true;
	h->id = id;
	snprintf(h->desc, sizeof(h->desc), "%s", obs_hotkey_get_description(key));
	return false;
}

static obs_module_t *load(const char *bin, const char *data)
{
	obs_module_t *mod = NULL;
	int r = obs_open_module(&mod, bin, data);
	if (r != MODULE_SUCCESS || !obs_init_module(mod)) {
		printf("FAIL load %s (%d)\n", bin, r);
		exit(1);
	}
	return mod;
}

int main(int argc, char **argv)
{
	if (argc < 4) {
		fprintf(stderr, "usage: %s blackout.plugin out_dir image\n", argv[0]);
		return 2;
	}
	const char *plugin = argv[1], *out = argv[2], *image = argv[3];
	setvbuf(stdout, NULL, _IONBF, 0);
	base_set_log_handler(log_handler, NULL);
	os_mkdirs(out);
	char cfg[1024];
	snprintf(cfg, sizeof(cfg), "%s/obs-config", out);
	os_mkdirs(cfg);
	if (!obs_startup("en-US", cfg, NULL)) {
		printf("FAIL obs_startup\n");
		return 1;
	}
#ifdef _WIN32
	const char *root = getenv("OBS_ROOT");
	if (!root) {
		printf("FAIL: set OBS_ROOT to the OBS folder (the one containing bin/ and data/)\n");
		return 1;
	}
	char dp[1024];
	snprintf(dp, sizeof(dp), "%s/data/libobs/", root);
	obs_add_data_path(dp);
#else
	obs_add_data_path(OBS_APP "/Frameworks/libobs.framework/Versions/A/Resources/");
#endif
	struct obs_audio_info ai = {.samples_per_sec = 48000, .speakers = SPEAKERS_STEREO};
	obs_reset_audio(&ai);
	struct obs_video_info vi = {0};
#ifdef _WIN32
	vi.graphics_module = "libobs-d3d11";
#else
	vi.graphics_module = OBS_APP "/Frameworks/libobs-opengl.dylib";
#endif
	vi.fps_num = 60;
	vi.fps_den = 1;
	vi.base_width = vi.output_width = W;
	vi.base_height = vi.output_height = H;
	vi.output_format = VIDEO_FORMAT_NV12;
	vi.colorspace = VIDEO_CS_709;
	vi.range = VIDEO_RANGE_PARTIAL;
	vi.scale_type = OBS_SCALE_BICUBIC;
	vi.gpu_conversion = true;
	if (obs_reset_video(&vi) != OBS_VIDEO_SUCCESS) {
		printf("FAIL obs_reset_video\n");
		return 1;
	}
	char bin[1024], data[1024];
#ifdef _WIN32
	snprintf(bin, sizeof(bin), "%s/core/image-source/image-source.dll", root);
	snprintf(data, sizeof(data), "%s/core/image-source/data", root);
	if (!os_file_exists(bin)) {
		snprintf(bin, sizeof(bin), "%s/obs-plugins/64bit/image-source.dll", root);
		snprintf(data, sizeof(data), "%s/data/obs-plugins/image-source", root);
	}
	load(bin, data);
	snprintf(bin, sizeof(bin), "%s", plugin);
	snprintf(data, sizeof(data), "%s", getenv("BO_DATA") ? getenv("BO_DATA") : "data");
	for (char *q = bin; *q; q++)
		if (*q == '\\')
			*q = '/';
	for (char *q = data; *q; q++)
		if (*q == '\\')
			*q = '/';
#else
	load(OBS_APP "/PlugIns/image-source.plugin/Contents/MacOS/image-source",
	     OBS_APP "/PlugIns/image-source.plugin/Contents/Resources");
	snprintf(bin, sizeof(bin), "%s/Contents/MacOS/blackout", plugin);
	snprintf(data, sizeof(data), "%s/Contents/Resources", plugin);
#endif
	load(bin, data);
	obs_hotkey_enable_callback_rerouting(true);

	obs_data_t *vs = obs_data_create();
	obs_data_set_string(vs, "file", image);
	obs_source_t *clip = obs_source_create("image_source", "Camera", vs, NULL);
	obs_data_release(vs);
	if (!clip) {
		printf("FAIL create image source\n");
		return 1;
	}
	obs_set_output_source(0, clip);
	os_sleep_ms(600);
	W = (int)obs_source_get_width(clip);
	H = (int)obs_source_get_height(clip);
	if (!W || !H) {
		printf("FAIL: image did not load\n");
		return 1;
	}
	uint8_t *ref = malloc(W * H * 4), *px = malloc(W * H * 4);
	snap(clip, out, "0-reference", ref);

	obs_source_t *flt = obs_source_create("om_blackout_filter", "Blackout", NULL, NULL);
	if (!flt) {
		printf("FAIL create filter\n");
		return 1;
	}
	obs_source_filter_add(clip, flt);
	os_sleep_ms(100);
	CHECK(!effect_failed, "effect compiled");

	snap(clip, out, "1-visible", px);
	CHECK(memcmp(at(px, 0.5, 0.5), at(ref, 0.5, 0.5), 4) == 0, "visible: centre unchanged");
	CHECK(at(px, 0.05, 0.05)[3] == 0, "visible: hole transparent");

	set(flt, "fade_out", 0.0, 0);
	set(flt, "faded", 1, 1);
	os_sleep_ms(100);
	snap(clip, out, "2-black", px);
	CHECK(lum(at(px, 0.5, 0.5)) <= 6, "faded: centre black");
	CHECK(at(px, 0.5, 0.5)[3] > 200, "faded: alpha kept (black, not see-through)");
	CHECK(at(px, 0.05, 0.05)[3] == 0, "faded: hole still transparent");

	set(flt, "fade_alpha", 1, 1);
	os_sleep_ms(50);
	snap(clip, out, "3-transparent", px);
	CHECK(at(px, 0.5, 0.5)[3] <= 2, "fade_alpha: centre transparent");
	set(flt, "fade_alpha", 0, 1);

	set(flt, "fade_in", 0.0, 0);
	set(flt, "faded", 0, 1);
	os_sleep_ms(100);
	snap(clip, out, "4-back", px);
	CHECK(memcmp(at(px, 0.5, 0.5), at(ref, 0.5, 0.5), 4) == 0, "fade in: centre back to original");

	set(flt, "fade_out", 2.0, 0);
	set(flt, "faded", 1, 1);
	os_sleep_ms(1000);
	snap(clip, out, "5-mid", px);
	int l0 = lum(at(ref, 0.5, 0.5)), l1 = lum(at(px, 0.5, 0.5));
	printf("mid-fade luminance %d of %d\n", l1, l0);
	CHECK(l1 > l0 * 15 / 100 && l1 < l0 * 85 / 100, "mid-fade: part way to black");

	/* hotkey */
	set(flt, "fade_out", 0.0, 0);
	set(flt, "faded", 0, 1);
	os_sleep_ms(700); /* also lets the label refresh run */
	struct find_hk h = {.parent = clip, .name = "blackout.toggle.Blackout", .id = OBS_INVALID_HOTKEY_ID};
	obs_enum_hotkeys(find_cb, &h);
	CHECK(h.id != OBS_INVALID_HOTKEY_ID, "hotkey registered on the parent source");
	printf("hotkey label: %s\n", h.desc);
	CHECK(strstr(h.desc, "Blackout") != NULL, "hotkey label names the filter");
	obs_hotkey_trigger_routed_callback(h.id, true);
	obs_hotkey_trigger_routed_callback(h.id, false);
	os_sleep_ms(100);
	snap(clip, out, "6-hotkey-black", px);
	CHECK(lum(at(px, 0.5, 0.5)) <= 6, "hotkey: fades to black");
	CHECK(get_faded(flt), "hotkey: settings say faded");
	obs_hotkey_trigger_routed_callback(h.id, true);
	obs_hotkey_trigger_routed_callback(h.id, false);
	os_sleep_ms(100);
	snap(clip, out, "7-hotkey-back", px);
	CHECK(memcmp(at(px, 0.5, 0.5), at(ref, 0.5, 0.5), 4) == 0, "hotkey again: back to original");
	CHECK(!get_faded(flt), "hotkey again: settings say visible");

	/* rename the filter: the hotkey follows, keeping its binding */
	obs_key_combination_t f13 = {.modifiers = 0, .key = OBS_KEY_F13};
	obs_hotkey_load_bindings(h.id, &f13, 1);
	obs_source_set_name(flt, "Fade A");
	struct find_hk h2 = {.parent = clip, .name = "blackout.toggle.Fade A", .id = OBS_INVALID_HOTKEY_ID};
	obs_enum_hotkeys(find_cb, &h2);
	CHECK(h2.id != OBS_INVALID_HOTKEY_ID, "rename: hotkey re-registered under the new name");
	struct find_hk h3 = {.parent = clip, .name = "blackout.toggle.Blackout", .id = OBS_INVALID_HOTKEY_ID};
	obs_enum_hotkeys(find_cb, &h3);
	CHECK(h3.id == OBS_INVALID_HOTKEY_ID, "rename: old hotkey gone");
	if (h2.id != OBS_INVALID_HOTKEY_ID) {
		obs_data_array_t *b = obs_hotkey_save(h2.id);
		CHECK(obs_data_array_count(b) == 1, "rename: F13 binding carried over");
		obs_data_array_release(b);
	}

	/* a second filter on the same source gets its own key */
	obs_source_t *other = obs_source_create("om_blackout_filter", "Fade B", NULL, NULL);
	obs_source_filter_add(clip, other);
	struct find_hk h4 = {.parent = clip, .name = "blackout.toggle.Fade B", .id = OBS_INVALID_HOTKEY_ID};
	obs_enum_hotkeys(find_cb, &h4);
	CHECK(h4.id != OBS_INVALID_HOTKEY_ID && h4.id != h2.id, "second filter: own hotkey");
	obs_source_filter_remove(clip, other);
	h4.id = OBS_INVALID_HOTKEY_ID;
	obs_enum_hotkeys(find_cb, &h4);
	CHECK(h4.id == OBS_INVALID_HOTKEY_ID, "removed filter: hotkey unregistered");
	obs_source_release(other);

	/* a scene collection saved while faded reopens visible */
	obs_source_filter_remove(clip, flt);
	obs_source_release(flt);
	obs_data_t *saved = obs_data_create();
	obs_data_set_bool(saved, "faded", true);
	obs_data_set_double(saved, "fade_out", 0.0);
	obs_source_t *flt2 = obs_source_create("om_blackout_filter", "Blackout", saved, NULL);
	obs_data_release(saved);
	obs_source_filter_add(clip, flt2);
	os_sleep_ms(200);
	snap(clip, out, "8-reopened", px);
	CHECK(memcmp(at(px, 0.5, 0.5), at(ref, 0.5, 0.5), 4) == 0, "saved faded: reopens visible");
	CHECK(!get_faded(flt2), "saved faded: settings reset to visible");

	/* scene collection reload: the parent's saved hotkey data holds the binding; the filter registers late */
	obs_data_t *hk = obs_data_create_from_json(
		"{\"blackout.toggle.Blackout\": [{\"key\": \"OBS_KEY_F14\"}]}");
	obs_data_t *vs2 = obs_data_create();
	obs_data_set_string(vs2, "file", image);
	obs_source_t *cam2 = obs_source_create("image_source", "Camera 2", vs2, hk);
	obs_data_release(vs2);
	obs_data_release(hk);
	obs_source_t *flt3 = obs_source_create("om_blackout_filter", "Blackout", NULL, NULL);
	obs_source_filter_add(cam2, flt3);
	obs_set_output_source(1, cam2); /* active, so it ticks */
	os_sleep_ms(500);
	struct find_hk h5 = {.parent = cam2, .name = "blackout.toggle.Blackout", .id = OBS_INVALID_HOTKEY_ID};
	obs_enum_hotkeys(find_cb, &h5);
	CHECK(h5.id != OBS_INVALID_HOTKEY_ID, "reload: hotkey registered on the reloaded source");
	if (h5.id != OBS_INVALID_HOTKEY_ID) {
		obs_data_array_t *b = obs_hotkey_save(h5.id);
		CHECK(obs_data_array_count(b) == 1, "reload: saved F14 binding restored");
		obs_data_array_release(b);
	}
	obs_set_output_source(1, NULL);
	obs_source_filter_remove(cam2, flt3);
	obs_source_release(flt3);
	obs_source_release(cam2);

	obs_source_filter_remove(clip, flt2);
	obs_source_release(flt2);

	/* Studio Mode puts a private duplicate of the scene on Program: its Blackout must follow the original */
	obs_scene_t *scene = obs_scene_create("Show");
	obs_sceneitem_t *item = obs_scene_add(scene, clip);
	obs_source_t *sflt = obs_source_create("om_blackout_filter", "Blackout", NULL, NULL);
	set(sflt, "fade_out", 0.0, 0);
	set(sflt, "fade_in", 0.0, 0);
	obs_source_filter_add(obs_scene_get_source(scene), sflt);
	obs_scene_t *prog = obs_scene_duplicate(scene, "Show", OBS_SCENE_DUP_PRIVATE_REFS);
	obs_set_output_source(0, obs_scene_get_source(prog));
	os_sleep_ms(100);
	snap(obs_scene_get_source(prog), out, "9-program-up", px);
	CHECK(memcmp(at(px, 0.5, 0.5), at(ref, 0.5, 0.5), 4) == 0, "studio: program copy visible");
	struct find_hk hs = {.parent = obs_scene_get_source(scene), .name = "blackout.toggle.Blackout",
			     .id = OBS_INVALID_HOTKEY_ID};
	obs_enum_hotkeys(find_cb, &hs);
	CHECK(hs.id != OBS_INVALID_HOTKEY_ID, "studio: scene hotkey registered");
	obs_hotkey_trigger_routed_callback(hs.id, true);
	os_sleep_ms(150);
	snap(obs_scene_get_source(prog), out, "10-program-black", px);
	CHECK(lum(at(px, 0.5, 0.5)) <= 6, "studio: original's hotkey fades the program copy");
	obs_scene_t *prog2 = obs_scene_duplicate(scene, "Show", OBS_SCENE_DUP_PRIVATE_REFS);
	obs_set_output_source(0, obs_scene_get_source(prog2));
	obs_scene_release(prog);
	os_sleep_ms(150);
	snap(obs_scene_get_source(prog2), out, "11-program-recut", px);
	CHECK(lum(at(px, 0.5, 0.5)) <= 6, "studio: transitioning a faded scene keeps it black");
	obs_set_output_source(0, clip);
	obs_scene_release(prog2);
	obs_source_filter_remove(obs_scene_get_source(scene), sflt);
	obs_source_release(sflt);
	obs_sceneitem_remove(item);
	obs_scene_release(scene);

	/* churn: add/rename/remove while the video thread runs — no crash, no leftover hotkeys */
	for (int i = 0; i < (getenv("BO_NOCHURN") ? 0 : 300); i++) {
		obs_source_t *c = obs_source_create("om_blackout_filter", "Churn", NULL, NULL);
		obs_source_filter_add(clip, c);
		obs_source_set_name(c, "Churn 2");
		obs_source_filter_remove(clip, c);
		obs_source_release(c);
	}
	os_sleep_ms(300);
	struct find_hk hc = {.parent = clip, .name = "blackout.toggle.Churn 2", .id = OBS_INVALID_HOTKEY_ID};
	obs_enum_hotkeys(find_cb, &hc);
	CHECK(hc.id == OBS_INVALID_HOTKEY_ID, "churn: no hotkey left behind");
	obs_set_output_source(0, NULL);
	obs_source_release(clip);
	free(ref);
	free(px);
	printf(fails ? "%d failures\n" : "host: all ok\n", fails);
	obs_shutdown();
	return fails;
}
