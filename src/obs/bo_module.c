/* Blackout — OBS module: registers the fade-to-black filter. */
#include <obs-module.h>
#include "obs/bo_filter.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("blackout", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Blackout: fades a source or scene to black and back on its own hotkey";
}

bool obs_module_load(void)
{
	obs_register_source(&bo_filter_info);
	blog(LOG_INFO, "[blackout] loaded");
	return true;
}
