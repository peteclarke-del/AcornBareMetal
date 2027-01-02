/* The rows measured on a Pi 3B+ and a Pi 4B (2027-01-02, 1280x720, the
 * median of three or five windows of the MODE 2 triangle loop) against what
 * the cost rule offers. A row is offered when the busiest field measured
 * with the option on is within 17 ms (85% of a field). */
#include "bbc_cost.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define LIMIT_MS 17.0
#define FIELD_MS 20.0

typedef struct {
    bbc_host_family_t board;
    bbc_model_t model;
    bbc_picture_t picture;
    bbc_display_t display;
    bbc_overclock_t rate;
    double ms;  /* busiest field measured; 0 when the row was never run */
    int offered;
    int peak;   /* refused on a real game's field at this step, not on this
                   row's own measurement */
} row_t;

#define P3 BBC_HOST_PI3
#define P4 BBC_HOST_PI4
#define P5 BBC_HOST_PI5
#define R16 BBC_OVERCLOCK_16X
#define R32 BBC_OVERCLOCK_32X
#define R64 BBC_OVERCLOCK_64X
#define B BBC_MODEL_B
#define M BBC_MODEL_MASTER128
#define E BBC_MODEL_ELECTRON
#define S BBC_DISPLAY_RGB_STRONG
#define NS BBC_DISPLAY_GENERIC
#define Q BBC_PICTURE_4_3
#define ST BBC_PICTURE_STRETCH
#define W BBC_PICTURE_WHOLE

static const row_t k_rows[] = {
    /* Pi 3B+, 1400 MHz. Boulder Dash in play peaked at 13.2 ms at 2x (13.4 ms
     * stretched) and 17.3 ms at 4x. On the Electron Elite ran 15.8 ms at 8x
     * and overran at 16x, and Snapper in play peaked at 17.2 ms at 8x. The
     * BBC rows at 8x are the window before the overrun guard stepped down. */
    {P3, B, Q, NS, BBC_OVERCLOCK_OFF, 7.39, 1, 0},
    {P3, B, ST, S, BBC_OVERCLOCK_OFF, 8.49, 1, 0},
    {P3, B, W, S, BBC_OVERCLOCK_OFF, 8.48, 1, 0},
    {P3, B, Q, S, BBC_OVERCLOCK_2X, 11.04, 1, 0},
    {P3, B, ST, S, BBC_OVERCLOCK_2X, 12.09, 1, 0},
    {P3, B, W, S, BBC_OVERCLOCK_2X, 12.03, 1, 0},
    {P3, B, Q, S, BBC_OVERCLOCK_4X, 15.36, 0, 1},
    {P3, B, ST, S, BBC_OVERCLOCK_4X, 16.44, 0, 1},
    {P3, B, Q, S, BBC_OVERCLOCK_8X, 23.63, 0, 0},
    {P3, M, Q, NS, BBC_OVERCLOCK_OFF, 7.53, 1, 0},
    {P3, M, ST, S, BBC_OVERCLOCK_OFF, 8.60, 1, 0},
    {P3, M, W, S, BBC_OVERCLOCK_OFF, 8.23, 1, 0},
    {P3, M, Q, S, BBC_OVERCLOCK_2X, 12.15, 1, 0},
    {P3, M, ST, S, BBC_OVERCLOCK_2X, 12.64, 1, 0},
    {P3, M, W, S, BBC_OVERCLOCK_2X, 12.12, 1, 0},
    {P3, M, Q, S, BBC_OVERCLOCK_4X, 16.87, 0, 1},
    {P3, M, Q, S, BBC_OVERCLOCK_8X, 24.71, 0, 0},
    {P3, E, Q, NS, BBC_OVERCLOCK_OFF, 5.22, 1, 0},
    {P3, E, ST, S, BBC_OVERCLOCK_OFF, 6.01, 1, 0},
    {P3, E, W, S, BBC_OVERCLOCK_OFF, 5.58, 1, 0},
    {P3, E, Q, S, BBC_OVERCLOCK_2X, 6.29, 1, 0},
    {P3, E, ST, S, BBC_OVERCLOCK_2X, 7.25, 1, 0},
    {P3, E, Q, S, BBC_OVERCLOCK_4X, 7.86, 1, 0},
    {P3, E, ST, S, BBC_OVERCLOCK_4X, 8.78, 1, 0},
    {P3, E, W, S, BBC_OVERCLOCK_4X, 8.30, 1, 0},
    {P3, E, Q, S, BBC_OVERCLOCK_8X, 10.38, 0, 1},
    {P3, E, ST, S, BBC_OVERCLOCK_8X, 11.39, 0, 1},
    {P3, E, Q, S, R16, 15.66, 0, 1},
    {P3, E, ST, S, R16, 16.70, 0, 1},
    /* Pi 4B, 1500 MHz. Boulder Dash in play peaked at 11.4 ms at 4x
     * stretched and 16.5 ms at 8x. On the Electron Elite ran 16.9 ms at 16x
     * (17.5 ms stretched) and Snapper in play peaked at 20.1 ms. */
    {P4, B, Q, NS, BBC_OVERCLOCK_OFF, 4.91, 1, 0},
    {P4, B, ST, S, BBC_OVERCLOCK_OFF, 6.15, 1, 0},
    {P4, B, W, S, BBC_OVERCLOCK_OFF, 5.54, 1, 0},
    {P4, B, Q, S, BBC_OVERCLOCK_2X, 6.94, 1, 0},
    {P4, B, ST, S, BBC_OVERCLOCK_2X, 8.43, 1, 0},
    {P4, B, W, S, BBC_OVERCLOCK_2X, 7.77, 1, 0},
    {P4, B, Q, S, BBC_OVERCLOCK_4X, 10.10, 1, 0},
    {P4, B, ST, S, BBC_OVERCLOCK_4X, 12.32, 1, 0},
    {P4, B, Q, S, BBC_OVERCLOCK_8X, 16.44, 0, 1},
    {P4, B, Q, S, R16, 27.73, 0, 0},
    {P4, B, Q, S, BBC_OVERCLOCK_MAX, 10.93, 1, 0},
    {P4, M, Q, NS, BBC_OVERCLOCK_OFF, 4.80, 1, 0},
    {P4, M, ST, S, BBC_OVERCLOCK_OFF, 6.23, 1, 0},
    {P4, M, W, S, BBC_OVERCLOCK_OFF, 5.68, 1, 0},
    {P4, M, Q, S, BBC_OVERCLOCK_2X, 7.40, 1, 0},
    {P4, M, ST, S, BBC_OVERCLOCK_2X, 9.11, 1, 0},
    {P4, M, W, S, BBC_OVERCLOCK_2X, 7.92, 1, 0},
    {P4, M, Q, S, BBC_OVERCLOCK_4X, 10.36, 1, 0},
    {P4, M, ST, S, BBC_OVERCLOCK_4X, 12.38, 1, 0},
    {P4, M, Q, S, BBC_OVERCLOCK_8X, 16.52, 0, 1},
    {P4, M, Q, S, BBC_OVERCLOCK_MAX, 10.50, 1, 0},
    {P4, E, Q, NS, BBC_OVERCLOCK_OFF, 3.64, 1, 0},
    {P4, E, ST, S, BBC_OVERCLOCK_OFF, 4.48, 1, 0},
    {P4, E, W, S, BBC_OVERCLOCK_OFF, 4.00, 1, 0},
    {P4, E, Q, S, BBC_OVERCLOCK_2X, 4.35, 1, 0},
    {P4, E, ST, S, BBC_OVERCLOCK_2X, 5.28, 1, 0},
    {P4, E, Q, S, BBC_OVERCLOCK_4X, 5.45, 1, 0},
    {P4, E, ST, S, BBC_OVERCLOCK_4X, 6.55, 1, 0},
    {P4, E, W, S, BBC_OVERCLOCK_4X, 5.81, 1, 0},
    {P4, E, Q, S, BBC_OVERCLOCK_8X, 7.94, 1, 0},
    {P4, E, ST, S, BBC_OVERCLOCK_8X, 8.44, 1, 0},
    {P4, E, Q, S, R16, 11.28, 0, 1},
    {P4, E, ST, S, R16, 12.93, 0, 1},
    {P4, E, Q, S, R32, 17.74, 0, 0},
    {P4, E, ST, S, R32, 19.18, 0, 0},
    {P4, E, Q, S, R64, 0.0, 0, 0},
    {P4, E, Q, S, BBC_OVERCLOCK_MAX, 0.0, 1, 0},
    /* The Pi 5 (2400 MHz at 2.4 instructions a clock, from a Pi 500 against
     * a Pi 4B): what the rule offers, with no measured field behind it
     * (ms 0), so these rows pin what the rule returns, not a measurement. */
    {P5, B, Q, NS, BBC_OVERCLOCK_8X, 0.0, 1, 0},
    {P5, B, Q, S, R16, 0.0, 1, 0},
    {P5, B, ST, S, R16, 0.0, 1, 0},
    {P5, B, Q, S, R32, 0.0, 0, 0},
    {P5, B, Q, S, R64, 0.0, 0, 0},
    {P5, M, Q, S, R16, 0.0, 1, 0},
    {P5, M, ST, S, R16, 0.0, 1, 0},
    {P5, M, Q, S, R32, 0.0, 0, 0},
    {P5, E, Q, S, R16, 0.0, 1, 0},
    {P5, E, ST, S, R32, 0.0, 1, 0},
    {P5, E, W, S, R32, 0.0, 1, 0},
    {P5, E, Q, S, R64, 0.0, 0, 0},
    {P5, E, Q, S, BBC_OVERCLOCK_MAX, 0.0, 1, 0},
};

/* The load the rule predicts for a row, in thousands of instructions a field. */
static unsigned predicted_k(const row_t *r)
{
    return bbc_cost_base_k(r->model) +
           (bbc_cost_options_k(r->picture, r->display, BBC_STATUSBAR_OFF) +
            bbc_cost_overclock_k(r->model, r->rate)) *
               BBC_COST_MARGIN_X10 / 10u;
}

static int model_offers(const row_t *r)
{
    bbc_host_t h;

    bbc_host_make(&h, r->board, 0);
    return bbc_cost_fits(&h, r->picture, r->display, BBC_STATUSBAR_OFF) &&
           bbc_cost_overclock_fits(&h, r->model, r->rate, r->picture,
                                   r->display, BBC_STATUSBAR_OFF);
}

/* The menu names the board that holds a step, and says so plainly when no
 * supported board does. */
static void check_needs(bbc_model_t model, bbc_overclock_t rate,
                        const char *want)
{
    const char *got = bbc_cost_overclock_needs(model, rate, BBC_PICTURE_4_3,
                                               BBC_DISPLAY_GENERIC,
                                               BBC_STATUSBAR_OFF);

    if (strcmp(got, want) != 0) {
        printf("FAIL needs: model %d rate %d: \"%s\", expected \"%s\"\n",
               (int)model, (int)rate, got, want);
        failures++;
    }
}

int main(void)
{
    check_needs(B, BBC_OVERCLOCK_8X, "a Pi 5 or later");
    check_needs(B, R16, "a Pi 5 or later");
    check_needs(B, R32, "a faster board");
    check_needs(B, R64, "a faster board");
    check_needs(E, BBC_OVERCLOCK_8X, "a Pi 4 or later");
    check_needs(E, R16, "a Pi 5 or later");
    check_needs(E, R32, "a Pi 5 or later");
    check_needs(E, R64, "a faster board");
    for (unsigned i = 0; i < sizeof(k_rows) / sizeof(k_rows[0]); i++) {
        const row_t *r = &k_rows[i];
        int rule = r->ms != 0.0 ? r->ms <= LIMIT_MS : r->offered;

        if (model_offers(r) != r->offered) {
            printf("FAIL row %u: board %d model %d picture %d rate %d: offered %d, expected %d\n",
                   i, (int)r->board, (int)r->model, (int)r->picture,
                   (int)r->rate, model_offers(r), r->offered);
            failures++;
        }
        /* The model never predicts less than the row measured, converting
         * milliseconds with the board's own clock and IPC. */
        /* Max starts at 2x and climbs, so its row is the governor's, not a rate. */
        if (r->ms != 0.0 && r->rate != BBC_OVERCLOCK_MAX) {
            bbc_host_t h;

            bbc_host_make(&h, r->board, 0);
            if (r->ms * bbc_host_capacity_k(&h) / FIELD_MS > predicted_k(r)) {
                printf("FAIL row %u: measured %.2f ms is %.0f k, model says %u k\n", i,
                       r->ms, r->ms * bbc_host_capacity_k(&h) / FIELD_MS, predicted_k(r));
                failures++;
            }
        }
        /* The expectation is the rule as written, apart from the rows marked
         * as refused on a longer peak. */
        if (r->peak ? (rule != 1 || r->offered) : rule != r->offered) {
            printf("FAIL row %u: expectation disagrees with the measurement\n", i);
            failures++;
        }
    }
    if (failures == 0) {
        printf("cost matrix tests passed\n");
        return 0;
    }
    return 1;
}
