/* Blackout — fade core: a progress value that moves toward visible (0) or black (1) in real time.
 * Progress is linear in time; bo_fade_amount shapes it into the darkness actually drawn, so turning
 * around mid-fade continues from the same spot with no jump. */
#pragma once

enum bo_curve { BO_CURVE_LINEAR = 0, BO_CURVE_SMOOTH = 1, BO_CURVE_SLOW_TAIL = 2 };

typedef struct {
	double progress; /* 0 visible .. 1 black, linear in time */
	int target;      /* 0 visible, 1 black */
} bo_fade;

void bo_fade_init(bo_fade *f);
void bo_fade_set_target(bo_fade *f, int black);
void bo_fade_toggle(bo_fade *f);
/* Moves progress toward the target: to black over out_secs, back to visible over in_secs.
 * A duration <= 0 (or NaN) jumps; dt < 0 or NaN does nothing. */
void bo_fade_step(bo_fade *f, double dt, double out_secs, double in_secs);
/* Darkness 0..1 for a progress: linear, smooth (smoothstep) or slow-tail (1-(1-p)^3). */
double bo_fade_amount(double progress, int curve);
/* 1 when fully visible and staying there. */
int bo_fade_idle(const bo_fade *f);
