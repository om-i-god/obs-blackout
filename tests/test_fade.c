/* Unit tests for the fade core: stepping, reversal, clamping, curves. Exit code = failures. */
#include "core/bo_fade.h"
#include <math.h>
#include <stdio.h>

static int fails;
#define CHECK(c, msg)                                                  \
	do {                                                           \
		if (!(c)) {                                            \
			printf("FAIL: %s (line %d)\n", msg, __LINE__); \
			fails++;                                       \
		}                                                      \
	} while (0)
#define NEAR(a, b) (fabs((a) - (b)) < 1e-9)

int main(void)
{
	bo_fade f;
	bo_fade_init(&f);
	CHECK(f.progress == 0.0 && f.target == 0, "init visible");
	CHECK(bo_fade_idle(&f), "init idle");

	bo_fade_set_target(&f, 1);
	CHECK(!bo_fade_idle(&f), "targeted black is not idle");
	bo_fade_step(&f, 0.5, 2.0, 1.0);
	bo_fade_step(&f, 0.5, 2.0, 1.0);
	CHECK(NEAR(f.progress, 0.5), "half way after 1 s of a 2 s fade");
	bo_fade_step(&f, 5.0, 2.0, 1.0);
	CHECK(f.progress == 1.0, "clamped at black");

	/* reversal mid-fade: no jump, continues from current progress */
	bo_fade_init(&f);
	bo_fade_set_target(&f, 1);
	bo_fade_step(&f, 0.5, 2.0, 1.0);
	CHECK(NEAR(f.progress, 0.25), "quarter way");
	double before = bo_fade_amount(f.progress, BO_CURVE_SMOOTH);
	bo_fade_toggle(&f);
	CHECK(f.target == 0, "toggle reverses target");
	CHECK(bo_fade_amount(f.progress, BO_CURVE_SMOOTH) == before, "no jump on reversal");
	bo_fade_step(&f, 0.1, 2.0, 1.0);
	CHECK(NEAR(f.progress, 0.15), "reversal uses fade-in rate");
	bo_fade_toggle(&f);
	CHECK(f.target == 1, "toggle again");

	/* durations changed between steps keep progress */
	bo_fade_init(&f);
	bo_fade_set_target(&f, 1);
	bo_fade_step(&f, 0.5, 2.0, 1.0);
	bo_fade_step(&f, 1.0, 4.0, 1.0);
	CHECK(NEAR(f.progress, 0.5), "duration change keeps progress");

	/* zero duration, stalls, junk dt */
	bo_fade_init(&f);
	bo_fade_set_target(&f, 1);
	bo_fade_step(&f, 0.0, 0.0, 1.0);
	CHECK(f.progress == 1.0, "0 s fade-out jumps");
	bo_fade_set_target(&f, 0);
	bo_fade_step(&f, 0.0, 1.0, 0.0);
	CHECK(f.progress == 0.0 && bo_fade_idle(&f), "0 s fade-in jumps");
	bo_fade_set_target(&f, 1);
	bo_fade_step(&f, 2.0, 3.0, 1.0);
	CHECK(NEAR(f.progress, 2.0 / 3.0), "2 s stall on a 3 s fade");
	double p = f.progress;
	bo_fade_step(&f, NAN, 3.0, 1.0);
	CHECK(f.progress == p, "NaN dt ignored");
	bo_fade_step(&f, -1.0, 3.0, 1.0);
	CHECK(f.progress == p, "negative dt ignored");
	bo_fade_step(&f, 0.1, NAN, 1.0);
	CHECK(f.progress >= 0.0 && f.progress <= 1.0, "NaN duration stays in range");
	bo_fade_set_target(&f, 7);
	CHECK(f.target == 1, "target normalised to 0/1");

	/* curves */
	for (int c = 0; c <= 2; c++) {
		CHECK(bo_fade_amount(0.0, c) == 0.0, "curve 0 at 0");
		CHECK(bo_fade_amount(1.0, c) == 1.0, "curve 1 at 1");
	}
	CHECK(NEAR(bo_fade_amount(0.5, BO_CURVE_LINEAR), 0.5), "linear mid");
	CHECK(NEAR(bo_fade_amount(0.5, BO_CURVE_SMOOTH), 0.5), "smooth mid");
	CHECK(NEAR(bo_fade_amount(0.5, BO_CURVE_SLOW_TAIL), 0.875), "slow-tail mid");
	CHECK(bo_fade_amount(0.3, 99) == bo_fade_amount(0.3, BO_CURVE_SMOOTH), "unknown curve is smooth");

	printf(fails ? "%d failures\n" : "fade: all ok\n", fails);
	return fails;
}
