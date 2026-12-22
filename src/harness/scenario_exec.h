#ifndef BBC_SCENARIO_EXEC_H
#define BBC_SCENARIO_EXEC_H

#include "scenario.h"

#include <stddef.h>

typedef enum {
    BBC_SCENARIO_EXEC_PASS = 0,
    BBC_SCENARIO_EXEC_FAIL,
    BBC_SCENARIO_EXEC_UNSUPPORTED
} bbc_scenario_exec_result_t;

/* Resolve a logical asset name to a file path. Return 0 on success. */
typedef int (*bbc_scenario_asset_path_fn)(void *user, const char *name,
                                          char *path, size_t path_cap);

bbc_scenario_exec_result_t bbc_scenario_execute(
    const bbc_scenario_t *scenario, bbc_scenario_asset_path_fn asset_path,
    void *asset_user, char *detail, size_t detail_cap);

#endif
