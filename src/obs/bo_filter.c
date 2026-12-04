/* Blackout — the filter. Owns one bo_fade, steps it each video tick, and darkens the picture by the
 * shaped amount. A per-filter hotkey (and the "faded" setting) flips the target; the hotkey thread
 * only writes `want`, the video thread is the only one that touches the fade itself. */
#include <obs-module.h>
#include <util/threading.h>
#include <util/dstr.h>
#include <string.h>
#include "core/bo_fade.h"
#include "obs/bo_filter.h"

#define S_FADED "faded"
#define S_OUT "fade_out"
#define S_IN "fade_in"
#define S_CURVE "curve"
#define S_ALPHA "fade_alpha"

struct bo_filter {
	obs_source_t *context;
	gs_effect_t *effect;
	gs_eparam_t *p_amount, *p_alpha;

	volatile long want; /* 0 visible, 1 black: written by hotkey/update, read by video_tick */
	bo_fade fade;       /* video thread only */
	double out_secs, in_secs;
	int curve;
	bool fade_alpha;

	/* hotkey lives on the parent source (libobs won't register one on a filter) */
	obs_hotkey_id hotkey;
	obs_source_t *hk_parent; /* compared only, never dereferenced */
	struct dstr hk_name;     /* filter name it was registered under */
	float hk_timer;
};

static const char *bo_get_name(void *unused)
{
	(void)unused;
	return obs_module_text("Blackout");
}

static void bo_on_hotkey(void *data, obs_hotkey_id id, obs_hotkey_t *hk, bool pressed)
{
	(void)id;
	(void)hk;
	struct bo_filter *f = data;
	if (!pressed)
		return;
	long black = !os_atomic_load_long(&f->want);
	os_atomic_set_long(&f->want, black);
	/* keep the properties checkbox / websocket reads in step (no update call: the target is already set) */
	obs_data_t *st = obs_source_get_settings(f->context);
	obs_data_set_bool(st, S_FADED, black != 0);
	obs_data_release(st);
}

static void bo_drop_hotkey(struct bo_filter *f)
{
	if (f->hotkey != OBS_INVALID_HOTKEY_ID)
		obs_hotkey_unregister(f->hotkey);
	f->hotkey = OBS_INVALID_HOTKEY_ID;
	f->hk_parent = NULL;
	dstr_free(&f->hk_name);
}

/* (Re)registers the toggle hotkey on the current parent, named after the filter so several Blackout
 * filters on one source keep separate keys. A rename on the same parent carries the binding over. */
static void bo_sync_hotkey(struct bo_filter *f)
{
	obs_source_t *parent = obs_filter_get_parent(f->context);
	const char *fname = obs_source_get_name(f->context);
	if (!fname)
		fname = "";
	if (parent == f->hk_parent && f->hotkey != OBS_INVALID_HOTKEY_ID && dstr_cmp(&f->hk_name, fname) == 0)
		return;
	obs_data_array_t *keep = NULL;
	if (f->hotkey != OBS_INVALID_HOTKEY_ID && parent == f->hk_parent)
		keep = obs_hotkey_save(f->hotkey);
	bo_drop_hotkey(f);
	if (!parent)
		goto done;
	struct dstr name = {0}, desc = {0};
	dstr_printf(&name, "blackout.toggle.%s", fname);
	dstr_printf(&desc, "%s (%s)", obs_module_text("Blackout.Hotkey"), fname);
	f->hotkey = obs_hotkey_register_source(parent, name.array, desc.array, bo_on_hotkey, f);
	dstr_free(&name);
	dstr_free(&desc);
	if (f->hotkey != OBS_INVALID_HOTKEY_ID) {
		f->hk_parent = parent;
		dstr_copy(&f->hk_name, fname);
		if (keep)
			obs_hotkey_load(f->hotkey, keep);
	}
done:
	obs_data_array_release(keep);
}

static void bo_update(void *data, obs_data_t *st)
{
	struct bo_filter *f = data;
	f->out_secs = obs_data_get_double(st, S_OUT);
	f->in_secs = obs_data_get_double(st, S_IN);
	f->curve = (int)obs_data_get_int(st, S_CURVE);
	f->fade_alpha = obs_data_get_bool(st, S_ALPHA);
	os_atomic_set_long(&f->want, obs_data_get_bool(st, S_FADED) ? 1 : 0);
}

static void *bo_create(obs_data_t *st, obs_source_t *context)
{
	struct bo_filter *f = bzalloc(sizeof(*f));
	f->context = context;
	bo_fade_init(&f->fade);
	/* always start visible, whatever was saved */
	obs_data_set_bool(st, S_FADED, false);

	char *path = obs_module_file("effects/blackout.effect");
	obs_enter_graphics();
	f->effect = path ? gs_effect_create_from_file(path, NULL) : NULL;
	obs_leave_graphics();
	if (!f->effect) {
		blog(LOG_ERROR, "[blackout] could not load %s", path ? path : "effects/blackout.effect");
	} else {
		f->p_amount = gs_effect_get_param_by_name(f->effect, "amount");
		f->p_alpha = gs_effect_get_param_by_name(f->effect, "fade_alpha");
	}
	bfree(path);

	f->hotkey = OBS_INVALID_HOTKEY_ID;
	bo_update(f, st);
	return f;
}

static void bo_destroy(void *data)
{
	struct bo_filter *f = data;
	bo_drop_hotkey(f);
	obs_enter_graphics();
	gs_effect_destroy(f->effect);
	obs_leave_graphics();
	bfree(f);
}

static void bo_tick(void *data, float seconds)
{
	struct bo_filter *f = data;
	bo_fade_set_target(&f->fade, (int)os_atomic_load_long(&f->want));
	bo_fade_step(&f->fade, seconds, f->out_secs, f->in_secs);
	f->hk_timer -= seconds;
	if (f->hk_timer <= 0.0f) {
		f->hk_timer = 0.25f;
		bo_sync_hotkey(f);
	}
}

static void bo_filter_remove(void *data, obs_source_t *parent)
{
	(void)parent;
	bo_drop_hotkey(data);
}

static void bo_render(void *data, gs_effect_t *unused)
{
	(void)unused;
	struct bo_filter *f = data;
	double amount = bo_fade_amount(f->fade.progress, f->curve);
	if (!f->effect || bo_fade_idle(&f->fade) || amount <= 0.0) {
		obs_source_skip_video_filter(f->context);
		return;
	}
	if (!obs_source_process_filter_begin(f->context, GS_RGBA, OBS_ALLOW_DIRECT_RENDERING))
		return;
	gs_effect_set_float(f->p_amount, (float)amount);
	gs_effect_set_float(f->p_alpha, f->fade_alpha ? 1.0f : 0.0f);
	obs_source_process_filter_end(f->context, f->effect, 0, 0);
}

static obs_properties_t *bo_properties(void *data)
{
	(void)data;
	obs_properties_t *p = obs_properties_create();
	obs_properties_add_bool(p, S_FADED, obs_module_text("Blackout.Faded"));
	obs_property_t *o = obs_properties_add_float_slider(p, S_OUT, obs_module_text("Blackout.FadeOut"), 0.0, 60.0, 0.1);
	obs_property_float_set_suffix(o, " s");
	obs_property_t *i = obs_properties_add_float_slider(p, S_IN, obs_module_text("Blackout.FadeIn"), 0.0, 60.0, 0.1);
	obs_property_float_set_suffix(i, " s");
	obs_property_t *c = obs_properties_add_list(p, S_CURVE, obs_module_text("Blackout.Curve"), OBS_COMBO_TYPE_LIST,
						    OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(c, obs_module_text("Blackout.Curve.Smooth"), BO_CURVE_SMOOTH);
	obs_property_list_add_int(c, obs_module_text("Blackout.Curve.Linear"), BO_CURVE_LINEAR);
	obs_property_list_add_int(c, obs_module_text("Blackout.Curve.SlowTail"), BO_CURVE_SLOW_TAIL);
	obs_properties_add_bool(p, S_ALPHA, obs_module_text("Blackout.FadeAlpha"));
	return p;
}

static void bo_defaults(obs_data_t *st)
{
	obs_data_set_default_bool(st, S_FADED, false);
	obs_data_set_default_double(st, S_OUT, 3.0);
	obs_data_set_default_double(st, S_IN, 1.5);
	obs_data_set_default_int(st, S_CURVE, BO_CURVE_SMOOTH);
	obs_data_set_default_bool(st, S_ALPHA, false);
}

struct obs_source_info bo_filter_info = {
	.id = "om_blackout_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO,
	.get_name = bo_get_name,
	.create = bo_create,
	.destroy = bo_destroy,
	.update = bo_update,
	.video_tick = bo_tick,
	.video_render = bo_render,
	.get_properties = bo_properties,
	.get_defaults = bo_defaults,
	.filter_remove = bo_filter_remove,
};
