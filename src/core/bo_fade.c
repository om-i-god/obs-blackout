#include "core/bo_fade.h"

static double clamp01(double v)
{
	return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

void bo_fade_init(bo_fade *f)
{
	f->progress = 0.0;
	f->target = 0;
}

void bo_fade_set_target(bo_fade *f, int black)
{
	f->target = black ? 1 : 0;
}

void bo_fade_toggle(bo_fade *f)
{
	f->target = !f->target;
}

void bo_fade_step(bo_fade *f, double dt, double out_secs, double in_secs)
{
	if (!(dt >= 0.0)) /* negative or NaN */
		return;
	double goal = f->target ? 1.0 : 0.0;
	double secs = f->target ? out_secs : in_secs;
	if (!(secs > 0.0)) { /* zero, negative or NaN: jump */
		f->progress = goal;
		return;
	}
	double d = dt / secs;
	if (f->target)
		f->progress = f->progress + d >= 1.0 ? 1.0 : f->progress + d;
	else
		f->progress = f->progress - d <= 0.0 ? 0.0 : f->progress - d;
	f->progress = clamp01(f->progress);
}

double bo_fade_amount(double progress, int curve)
{
	double p = clamp01(progress);
	switch (curve) {
	case BO_CURVE_LINEAR:
		return p;
	case BO_CURVE_SLOW_TAIL: {
		double q = 1.0 - p;
		return 1.0 - q * q * q;
	}
	default:
		return p * p * (3.0 - 2.0 * p);
	}
}

int bo_fade_idle(const bo_fade *f)
{
	return f->target == 0 && f->progress <= 0.0;
}
