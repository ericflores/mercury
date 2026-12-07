/* test_acq_fold_switch -- the folded OFDM burst-acquisition search behind its
 * switch (modem_freedv_set_acq_fold / MERCURY_ACQ_FOLD).
 *
 * What must hold:
 *  - off unless asked for, and with it off an instance never runs the folded
 *    search or allocates its scratch buffer;
 *  - the switch reaches instances opened through the FreeDV backend, the
 *    environment wins over the ini setter, and MERCURY_RX_ALL does not turn it
 *    on;
 *  - on, feeding noise through DATAC16 exercises the folded search path.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "unity.h"
#include "freedv_api.h"
#include "freedv_api_internal.h"
#include "ofdm_internal.h"
#include "modem_freedv.h"
#include "modem_backend.h"

void setUp(void) {}
void tearDown(void) {}

static uint64_t rng_s = 20261207ULL;
static double uni(void)
{
    rng_s ^= rng_s >> 12; rng_s ^= rng_s << 25; rng_s ^= rng_s >> 27;
    return (double)((rng_s * 2685821657736338717ULL) >> 11) / 9007199254740992.0;
}
static double gauss(void)
{
    double u = uni(), v = uni();
    if (u < 1e-300) u = 1e-300;
    return sqrt(-2.0 * log(u)) * cos(2.0 * M_PI * v);
}

static const modem_backend_t *BE;

static void feed_noise_frames(struct freedv *f, int nframes)
{
    short buf[16384];
    unsigned char out[2048] = {0};
    for (int i = 0; i < nframes; i++) {
        int nin = freedv_nin(f);
        TEST_ASSERT_TRUE(nin <= (int)(sizeof(buf) / sizeof(buf[0])));
        for (int k = 0; k < nin; k++)
            buf[k] = (short)(300.0 * gauss());
        freedv_rawdatarx(f, out, buf);
    }
}

static void test_default_off_and_never_used(void)
{
    unsetenv("MERCURY_ACQ_FOLD");
    unsetenv("MERCURY_RX_ALL");
    modem_freedv_set_acq_fold(0);
    void *c = BE->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(c);
    BE->configure(c, 1, 0);
    struct freedv *f = (struct freedv *)c;
    TEST_ASSERT_EQUAL_INT(0, freedv_get_acq_fold_enable(f));
    feed_noise_frames(f, 40);
    TEST_ASSERT_EQUAL_INT(0, (int)f->ofdm->acq_fold_used);
    TEST_ASSERT_NULL(f->ofdm->acq_fold_buf);
    BE->close(c);
}

static void test_switch_reaches_backend_instances(void)
{
    unsetenv("MERCURY_ACQ_FOLD");
    unsetenv("MERCURY_RX_ALL");
    modem_freedv_set_acq_fold(1);
    int modes[] = { FREEDV_MODE_DATAC16, FREEDV_MODE_DATAC15, FREEDV_MODE_DATAC1,
                    FREEDV_MODE_DATAC3, FREEDV_MODE_DATAC17 };
    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        void *c = BE->open(modes[i]);
        TEST_ASSERT_NOT_NULL(c);
        TEST_ASSERT_EQUAL_INT(1, freedv_get_acq_fold_enable((struct freedv *)c));
        BE->close(c);
    }
    setenv("MERCURY_ACQ_FOLD", "0", 1); /* the environment wins */
    void *c = BE->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(c);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_acq_fold_enable((struct freedv *)c));
    BE->close(c);

    modem_freedv_set_acq_fold(0);
    setenv("MERCURY_ACQ_FOLD", "1", 1);
    c = BE->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(c);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_acq_fold_enable((struct freedv *)c));
    BE->close(c);

    unsetenv("MERCURY_ACQ_FOLD");
    c = BE->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(c);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_acq_fold_enable((struct freedv *)c));
    BE->close(c);

    /* MERCURY_RX_ALL does not turn it on */
    setenv("MERCURY_RX_ALL", "1", 1);
    c = BE->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(c);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_acq_fold_enable((struct freedv *)c));
    BE->close(c);

    unsetenv("MERCURY_ACQ_FOLD");
    unsetenv("MERCURY_RX_ALL");
}

static void test_enabled_runs_fold_on_noise(void)
{
    unsetenv("MERCURY_ACQ_FOLD");
    unsetenv("MERCURY_RX_ALL");
    modem_freedv_set_acq_fold(1);
    void *c = BE->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(c);
    BE->configure(c, 1, 0);
    struct freedv *f = (struct freedv *)c;
    TEST_ASSERT_EQUAL_INT(1, freedv_get_acq_fold_enable(f));
    feed_noise_frames(f, 40);
    TEST_ASSERT_TRUE(f->ofdm->acq_fold_used > 0);
    BE->close(c);
    modem_freedv_set_acq_fold(0);
}

int main(void)
{
    BE = &modem_backend_freedv;
    UNITY_BEGIN();
    RUN_TEST(test_default_off_and_never_used);
    RUN_TEST(test_switch_reaches_backend_instances);
    RUN_TEST(test_enabled_runs_fold_on_noise);
    return UNITY_END();
}
