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

	/* Everything below is guarded by `lock` (add/remove/rename arrive on UI, websocket and
	 * destruction threads; video_tick reads the mirror name). The hotkey lives on the parent source
	 * because libobs won't register one on a filter. Lock order: lock, then libobs' hotkeys mutex. */
	pthread_mutex_t lock;
	obs_hotkey_id hotkey;
	obs_source_t *hk_parent; /* valid while attached: filter_remove clears it before the parent goes */
	struct dstr self_name;   /* this filter's name */
	struct dstr mirror_name; /* private parent (Studio Mode copy): follow this public source's filter */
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

static void drop_hotkey_locked(struct bo_filter *f)
{
	if (f->hotkey != OBS_INVALID_HOTKEY_ID)
		obs_hotkey_unregister(f->hotkey);
	f->hotkey = OBS_INVALID_HOTKEY_ID;
	f->hk_parent = NULL;
}

/* Registers the toggle hotkey on `parent`, named after the filter so several Blackout filters on one
 * source keep separate keys. `keep` (may be NULL) is a binding to carry over from a rename. */
static void register_hotkey_locked(struct bo_filter *f, obs_source_t *parent, obs_data_array_t *keep)
{
	const char *fname = f->self_name.array ? f->self_name.array : "";
	struct dstr name = {0}, desc = {0};
	dstr_printf(&name, "blackout.toggle.%s", fname);
	dstr_printf(&desc, "%s (%s)", obs_module_text("Blackout.Hotkey"), fname);
	f->hotkey = obs_hotkey_register_source(parent, name.array, desc.array, bo_on_hotkey, f);
	dstr_free(&name);
	dstr_free(&desc);
	if (f->hotkey != OBS_INVALID_HOTKEY_ID) {
		f->hk_parent = parent;
		if (keep)
			obs_hotkey_load(f->hotkey, keep);
	}
}

static void bo_filter_add(void *data, obs_source_t *parent)
{
	struct bo_filter *f = data;
	pthread_mutex_lock(&f->lock);
	drop_hotkey_locked(f);
	dstr_free(&f->mirror_name);
	if (parent && obs_obj_is_private(parent)) {
		/* Studio Mode duplicate (or another private copy): no hotkey possible; follow the original */
		const char *pname = obs_source_get_name(parent);
		if (pname && *pname)
			dstr_copy(&f->mirror_name, pname);
	} else if (parent) {
		register_hotkey_locked(f, parent, NULL);
	}
	pthread_mutex_unlock(&f->lock);
}

static void bo_filter_remove(void *data, obs_source_t *parent)
{
	(void)parent;
	struct bo_filter *f = data;
	pthread_mutex_lock(&f->lock);
	drop_hotkey_locked(f);
	dstr_free(&f->mirror_name);
	pthread_mutex_unlock(&f->lock);
}

static void bo_on_rename(void *data, calldata_t *cd)
{
	struct bo_filter *f = data;
	const char *new_name = calldata_string(cd, "new_name");
	pthread_mutex_lock(&f->lock);
	dstr_copy(&f->self_name, new_name ? new_name : "");
	if (f->hk_parent) {
		obs_source_t *parent = f->hk_parent;
		obs_data_array_t *keep = obs_hotkey_save(f->hotkey);
		drop_hotkey_locked(f);
		register_hotkey_locked(f, parent, keep);
		obs_data_array_release(keep);
	}
	pthread_mutex_unlock(&f->lock);
}

/* On a private copy: take the fade (and how it is drawn) from the same-named filter on the public
 * original, so the hotkey, checkbox and websocket all drive what is on Program. */
static bool bo_follow_original(struct bo_filter *f)
{
	struct dstr pname = {0}, fname = {0};
	pthread_mutex_lock(&f->lock);
	if (f->mirror_name.len) {
		dstr_copy_dstr(&pname, &f->mirror_name);
		dstr_copy_dstr(&fname, &f->self_name);
	}
	pthread_mutex_unlock(&f->lock);
	bool ok = false;
	if (pname.len && fname.len) {
		obs_source_t *orig = obs_get_source_by_name(pname.array);
		obs_source_t *of = orig ? obs_source_get_filter_by_name(orig, fname.array) : NULL;
		if (of && strcmp(obs_source_get_unversioned_id(of), "om_blackout_filter") == 0) {
			struct bo_filter *o = obs_obj_get_data(of);
			if (o && o != f) {
				f->fade = o->fade;
				f->curve = o->curve;
				f->fade_alpha = o->fade_alpha;
				ok = true;
			}
		}
		obs_source_release(of);
		obs_source_release(orig);
	}
	dstr_free(&pname);
	dstr_free(&fname);
	return ok;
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
	pthread_mutex_init(&f->lock, NULL);
	dstr_copy(&f->self_name, obs_source_get_name(context) ? obs_source_get_name(context) : "");
	signal_handler_connect(obs_source_get_signal_handler(context), "rename", bo_on_rename, f);
	bo_update(f, st);
	return f;
}

static void bo_destroy(void *data)
{
	struct bo_filter *f = data;
	signal_handler_disconnect(obs_source_get_signal_handler(f->context), "rename", bo_on_rename, f);
	pthread_mutex_lock(&f->lock);
	drop_hotkey_locked(f);
	pthread_mutex_unlock(&f->lock);
	pthread_mutex_destroy(&f->lock);
	dstr_free(&f->self_name);
	dstr_free(&f->mirror_name);
	obs_enter_graphics();
	gs_effect_destroy(f->effect);
	obs_leave_graphics();
	bfree(f);
}

static void bo_tick(void *data, float seconds)
{
	struct bo_filter *f = data;
	if (bo_follow_original(f))
		return;
	bo_fade_set_target(&f->fade, (int)os_atomic_load_long(&f->want));
	bo_fade_step(&f->fade, seconds, f->out_secs, f->in_secs);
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
	.filter_add = bo_filter_add,
	.filter_remove = bo_filter_remove,
};
