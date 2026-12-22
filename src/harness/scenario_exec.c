#include "scenario_exec.h"

#include "bbc_machine.h"
#include "format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SNAPSHOT_SIZE ((BBC_MACHINE_TEXT_ROWS * (BBC_MACHINE_TEXT_COLS + 1)) + 1)

static void set_detail(char *detail, size_t cap, const char *text)
{
    if (detail != NULL && cap > 0)
    {
        (void)bbc_snprintf(detail, cap, "%s", text);
    }
}

static int bytes_match_pattern(const uint8_t *data, size_t size,
                               const char *pattern)
{
    size_t plen = strlen(pattern);
    int anchored = 0;

    if (plen >= 2u && pattern[0] == '^' && pattern[plen - 1u] == '$')
    {
        anchored = 1;
        pattern++;
        plen -= 2u;
    }
    if (anchored != 0)
    {
        return size == plen && (plen == 0u || memcmp(data, pattern, plen) == 0);
    }
    if (plen == 0u)
    {
        return 1;
    }
    if (size < plen)
    {
        return 0;
    }
    for (size_t i = 0; i + plen <= size; i++)
    {
        if (memcmp(data + i, pattern, plen) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static int text_match_pattern(const char *text, const char *pattern)
{
    size_t plen = strlen(pattern);
    int anchored = 0;

    if (plen >= 2u && pattern[0] == '^' && pattern[plen - 1u] == '$')
    {
        anchored = 1;
        pattern++;
        plen -= 2u;
    }
    if (anchored != 0)
    {
        return strlen(text) == plen &&
               (plen == 0u || memcmp(text, pattern, plen) == 0);
    }
    return strstr(text, pattern) != NULL;
}

static int text_snapshot_contains(const bbc_machine_t *machine,
                                  const char *pattern)
{
    char snapshot[SNAPSHOT_SIZE];

    bbc_machine_text_snapshot(machine, snapshot, sizeof(snapshot));
    return text_match_pattern(snapshot, pattern);
}

static uint8_t *read_asset_file(const char *path, size_t *size_out)
{
    FILE *f;
    long end;
    size_t size;
    uint8_t *buffer;
    size_t got;

    f = fopen(path, "rb");
    if (f == NULL)
    {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0)
    {
        (void)fclose(f);
        return NULL;
    }
    end = ftell(f);
    if (end < 0)
    {
        (void)fclose(f);
        return NULL;
    }
    size = (size_t)end;
    if (fseek(f, 0, SEEK_SET) != 0)
    {
        (void)fclose(f);
        return NULL;
    }
    buffer = (uint8_t *)malloc(size == 0u ? 1u : size);
    if (buffer == NULL)
    {
        (void)fclose(f);
        return NULL;
    }
    got = fread(buffer, 1, size, f);
    (void)fclose(f);
    if (got != size)
    {
        free(buffer);
        return NULL;
    }
    *size_out = size;
    return buffer;
}

static int load_slots_entry(bbc_machine_t *machine, const char *range_text,
                            size_t range_len, const char *spec,
                            bbc_scenario_asset_path_fn asset_path,
                            void *asset_user, char *detail, size_t detail_cap)
{
    char range[16];
    char name[BBC_SCENARIO_ASSET_NAME_MAX];
    int start = 0;
    int end = 0;
    const char *dash;

    if (range_len >= sizeof(range))
    {
        set_detail(detail, detail_cap, "profile slot range is too long");
        return -1;
    }
    memcpy(range, range_text, range_len);
    range[range_len] = '\0';
    dash = strchr(range, '-');
    if (dash != NULL)
    {
        start = atoi(range);
        end = atoi(dash + 1);
    }
    else
    {
        start = atoi(range);
        end = start;
    }
    if (start < 0 || end < start || end >= BBC_MACHINE_SLOT_COUNT)
    {
        set_detail(detail, detail_cap, "profile slot range is invalid");
        return -1;
    }
    if (strcmp(spec, "ram") == 0)
    {
        for (int slot = start; slot <= end; slot++)
        {
            bbc_machine_set_slot_ram(machine, slot);
        }
        return 0;
    }
    if (strlen(spec) >= sizeof(name))
    {
        set_detail(detail, detail_cap, "profile asset name is too long");
        return -1;
    }
    strcpy(name, spec);
    {
        char path[768];
        uint8_t *data;
        size_t size = 0;
        int slots = end - start + 1;

        if (asset_path == NULL ||
            asset_path(asset_user, name, path, sizeof(path)) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "cannot resolve asset: %s", name);
            return -1;
        }
        data = read_asset_file(path, &size);
        if (data == NULL)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "cannot read asset: %s", name);
            return -1;
        }
        if (size == BBC_MACHINE_ROM_SIZE && slots == 1)
        {
            if (bbc_machine_set_slot_rom(machine, start, data, size) != 0)
            {
                free(data);
                set_detail(detail, detail_cap, "cannot load ROM image");
                return -1;
            }
        }
        else if (size == (size_t)slots * BBC_MACHINE_ROM_SIZE)
        {
            for (int i = 0; i < slots; i++)
            {
                if (bbc_machine_set_slot_rom(
                        machine, start + i,
                        data + (size_t)i * BBC_MACHINE_ROM_SIZE,
                        BBC_MACHINE_ROM_SIZE) != 0)
                {
                    free(data);
                    set_detail(detail, detail_cap, "cannot load ROM image");
                    return -1;
                }
            }
        }
        else
        {
            free(data);
            (void)bbc_snprintf(detail, detail_cap,
                               "asset size does not fit slot range: %s", name);
            return -1;
        }
        free(data);
    }
    return 0;
}

static bbc_scenario_exec_result_t configure_profile(
    bbc_machine_t *machine, const bbc_scenario_t *scenario,
    bbc_scenario_asset_path_fn asset_path, void *asset_user, char *detail,
    size_t detail_cap)
{
    char work[BBC_SCENARIO_PROFILE_MAX];
    char *p;
    char mode[64];
    int have_language = 0;
    int language = 0;

    mode[0] = '\0';
    strcpy(work, scenario->has_profile ? scenario->profile : "");
    p = work;
    while (*p != '\0')
    {
        char *token;
        char *equals;

        while (*p == ' ' || *p == '\t')
        {
            p++;
        }
        if (*p == '\0')
        {
            break;
        }
        token = p;
        while (*p != '\0' && *p != ' ' && *p != '\t')
        {
            p++;
        }
        if (*p != '\0')
        {
            *p++ = '\0';
        }
        equals = strchr(token, '=');
        if (equals == NULL)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "invalid profile token: %s", token);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        *equals++ = '\0';
        if (strcmp(token, "slots") == 0)
        {
            char *item = equals;
            while (*item != '\0')
            {
                char *comma = strchr(item, ',');
                char *colon;
                char *slot_text;
                size_t slot_len;
                char *spec;

                if (comma != NULL)
                {
                    *comma = '\0';
                }
                colon = strchr(item, ':');
                if (colon == NULL)
                {
                    set_detail(detail, detail_cap,
                               "profile slots entry needs slot:value");
                    return BBC_SCENARIO_EXEC_FAIL;
                }
                *colon = '\0';
                slot_text = item;
                slot_len = strlen(slot_text);
                spec = colon + 1;
                if (load_slots_entry(machine, slot_text, slot_len, spec,
                                     asset_path, asset_user, detail,
                                     detail_cap) != 0)
                {
                    return BBC_SCENARIO_EXEC_FAIL;
                }
                if (comma == NULL)
                {
                    break;
                }
                item = comma + 1;
            }
        }
        else if (strcmp(token, "language") == 0)
        {
            language = atoi(equals);
            if (language < 0 || language >= BBC_MACHINE_SLOT_COUNT)
            {
                set_detail(detail, detail_cap,
                           "profile language slot is invalid");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            have_language = 1;
        }
        else if (strcmp(token, "mode") == 0)
        {
            (void)bbc_snprintf(mode, sizeof(mode), "%s", equals);
        }
        else
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "unsupported profile key: %s", token);
            return BBC_SCENARIO_EXEC_FAIL;
        }
    }
    if (have_language == 0 && bbc_machine_has_system_rom(machine) == 0)
    {
        set_detail(detail, detail_cap,
                   "scenario profile has no language entry");
        return BBC_SCENARIO_EXEC_FAIL;
    }
    if (have_language != 0)
    {
        bbc_machine_set_language_slot(machine, language);
    }
    if (mode[0] != '\0')
    {
        bbc_machine_set_mode(machine, mode);
    }
    return BBC_SCENARIO_EXEC_PASS;
}

static int step_expect_mem(const bbc_machine_t *machine,
                           const bbc_scenario_step_t *step)
{
    const char *addr_text = strstr(step->arg, "addr=");
    unsigned long addr;

    if (addr_text == NULL)
    {
        return 0;
    }
    addr = strtoul(addr_text + 5, NULL, 0);
    if (addr > 0xFFFFul)
    {
        return 0;
    }
    if (step->has_text != 0)
    {
        size_t len = strlen(step->text);
        for (size_t i = 0; i < len; i++)
        {
            if (bbc_machine_peek_memory(machine,
                                        (uint16_t)(addr + i)) !=
                (uint8_t)step->text[i])
            {
                return 0;
            }
        }
        return 1;
    }
    {
        const char *bytes_text = strstr(step->arg, "bytes=");
        const char *p;
        unsigned long expected_addr = addr;

        if (bytes_text == NULL)
        {
            return 0;
        }
        p = bytes_text + 6;
        while (*p != '\0')
        {
            char *end = NULL;
            unsigned long value;
            while (*p == ' ' || *p == ',')
            {
                p++;
            }
            if (*p == '\0')
            {
                break;
            }
            value = strtoul(p, &end, 0);
            if (end == p || value > 0xFFul)
            {
                return 0;
            }
            if (bbc_machine_peek_memory(machine,
                                        (uint16_t)expected_addr) !=
                (uint8_t)value)
            {
                return 0;
            }
            expected_addr++;
            p = end;
        }
        return 1;
    }
}

static bbc_scenario_exec_result_t run_step(
    bbc_machine_t *machine, const bbc_scenario_step_t *step, size_t index,
    const bbc_scenario_t *scenario, uint64_t *cycles_used,
    bbc_scenario_asset_path_fn asset_path, void *asset_user, char *detail,
    size_t detail_cap)
{
    uint64_t timeout_cycles =
        (uint64_t)scenario->timeout_fields * BBC_MACHINE_FIELD_CYCLES;

    switch (step->kind)
    {
    case BBC_SCENARIO_STEP_RESET:
        if (strcmp(step->option, "cold") == 0)
        {
            bbc_machine_reset(machine, BBC_MACHINE_RESET_COLD);
        }
        else if (strcmp(step->option, "break") == 0)
        {
            bbc_machine_reset(machine, BBC_MACHINE_RESET_BREAK);
        }
        else
        {
            bbc_machine_reset(machine, BBC_MACHINE_RESET_WARM);
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_RUN_FIELDS:
    {
        uint64_t add = (uint64_t)step->count * BBC_MACHINE_FIELD_CYCLES;
        if (*cycles_used + add > timeout_cycles)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (%s): timeout after %llu fields",
                               index + 1, step->command,
                               (unsigned long long)((*cycles_used + add) /
                                                    BBC_MACHINE_FIELD_CYCLES));
            return BBC_SCENARIO_EXEC_FAIL;
        }
        bbc_machine_run_cycles(machine, add);
        *cycles_used += add;
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_RUN_UNTIL_TEXT:
        while (text_snapshot_contains(machine, step->text) == 0)
        {
            uint64_t chunk;
            if (*cycles_used >= timeout_cycles)
            {
                char snapshot[SNAPSHOT_SIZE];
                char visible[120];
                size_t copy_len;
                bbc_machine_text_snapshot(machine, snapshot,
                                          sizeof(snapshot));
                copy_len = strlen(snapshot);
                if (copy_len >= sizeof(visible))
                {
                    copy_len = sizeof(visible) - 1u;
                }
                for (size_t i = 0; i < copy_len; i++)
                {
                    if (snapshot[i] == '\n' || snapshot[i] == '\r')
                    {
                        snapshot[i] = ' ';
                    }
                }
                memcpy(visible, snapshot, copy_len);
                visible[copy_len] = '\0';
                (void)bbc_snprintf(detail, detail_cap,
                                   "step %zu (run_until_text): timeout after "
                                   "%llu fields waiting for \"%s\" (text: %s)",
                                   index + 1,
                                   (unsigned long long)(*cycles_used /
                                                        BBC_MACHINE_FIELD_CYCLES),
                                   step->text, visible);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            chunk = timeout_cycles - *cycles_used;
            if (chunk > 128u)
            {
                chunk = 128u;
            }
            bbc_machine_run_cycles(machine, chunk);
            *cycles_used += chunk;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_EXPECT_TEXT:
        if (text_snapshot_contains(machine, step->text) == 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_text): \"%s\" not in Mode 7 "
                               "snapshot", index + 1, step->text);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_INSERT_TAPE:
    {
        char path[768];
        if (asset_path == NULL ||
            asset_path(asset_user, step->name, path, sizeof(path)) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (insert tape): cannot resolve %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        if (bbc_machine_load_tape_file(machine, path) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (insert tape): cannot read %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_SERIAL_LINE:
    {
        bbc_serial_line_t line;
        if (strcmp(step->name, "rts") == 0)
        {
            line = BBC_SERIAL_LINE_RTS;
        }
        else if (strcmp(step->name, "cts") == 0)
        {
            line = BBC_SERIAL_LINE_CTS;
        }
        else if (strcmp(step->name, "dcd") == 0)
        {
            line = BBC_SERIAL_LINE_DCD;
        }
        else
        {
            line = BBC_SERIAL_LINE_BREAK;
        }
        bbc_machine_set_serial_line(machine, line,
                                    strcmp(step->option, "asserted") == 0);
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_SERIAL_RX:
        bbc_machine_serial_rx(machine, (const uint8_t *)step->text,
                              strlen(step->text));
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_PRINTER_ACK:
        bbc_machine_set_printer_ack(machine,
                                    strcmp(step->option, "on") == 0);
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_VIA_PIN:
    {
        bbc_via_pin_t pin;
        if (strcmp(step->name, "cb1") == 0)
        {
            pin = BBC_VIA_PIN_CB1;
        }
        else if (strcmp(step->name, "cb2") == 0)
        {
            pin = BBC_VIA_PIN_CB2;
        }
        else if (strcmp(step->name, "ca1") == 0)
        {
            pin = BBC_VIA_PIN_CA1;
        }
        else
        {
            pin = BBC_VIA_PIN_CA2;
        }
        bbc_machine_via_pin(machine, pin,
                            strcmp(step->option, "high") == 0);
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_EXPECT_PRINTER:
    {
        size_t size = 0;
        const uint8_t *bytes = bbc_machine_printer_bytes(machine, &size);
        if (!bytes_match_pattern(bytes, size, step->text))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_printer): \"%s\" not in "
                               "%zu captured bytes",
                               index + 1, step->text, size);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_EXPECT_PRINTER_STROBES:
        if (bbc_machine_printer_strobes(machine) != step->count)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_printer_strobes): expected "
                               "%u, got %zu",
                               index + 1, step->count,
                               bbc_machine_printer_strobes(machine));
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_EXPECT_SERIAL_TX:
    {
        size_t size = 0;
        const uint8_t *bytes = bbc_machine_serial_tx(machine, &size);
        if (!bytes_match_pattern(bytes, size, step->text))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_serial_tx): pattern not in "
                               "%zu captured bytes",
                               index + 1, size);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_EXPECT_CASSETTE_MOTOR:
        if (bbc_machine_cassette_motor(machine) !=
            (strcmp(step->option, "on") == 0 ? 1 : 0))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_cassette_motor): not %s",
                               index + 1, step->option);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_EXPECT_MEM:
        if (!step_expect_mem(machine, step))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_mem): memory does not match",
                               index + 1);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_PRESS:
        if (bbc_machine_key_named(machine, step->name, 1) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (press): unknown key %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_RELEASE:
        if (bbc_machine_key_named(machine, step->name, 0) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (release): unknown key %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_TYPE:
        if (bbc_machine_type_text(machine, step->text) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (type): cannot queue text",
                               index + 1);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    default:
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (%s): step is not supported by the "
                           "current emulator core",
                           index + 1, step->command);
        return BBC_SCENARIO_EXEC_UNSUPPORTED;
    }
}

bbc_scenario_exec_result_t bbc_scenario_execute(
    const bbc_scenario_t *scenario, bbc_scenario_asset_path_fn asset_path,
    void *asset_user, char *detail, size_t detail_cap)
{
    bbc_machine_t *machine;
    bbc_scenario_exec_result_t result = BBC_SCENARIO_EXEC_PASS;
    uint64_t cycles_used = 0;

    if (scenario == NULL)
    {
        set_detail(detail, detail_cap, "missing scenario");
        return BBC_SCENARIO_EXEC_FAIL;
    }
    machine = bbc_machine_create();
    if (machine == NULL)
    {
        set_detail(detail, detail_cap, "out of memory creating machine");
        return BBC_SCENARIO_EXEC_FAIL;
    }
    for (size_t r = 0; r < scenario->require_count; r++)
    {
        if (strcmp(scenario->requires[r], "master128_system_rom") == 0)
        {
            char path[768];
            uint8_t *rom;
            size_t size = 0;

            if (asset_path == NULL ||
                asset_path(asset_user, "master128_system_rom", path,
                           sizeof(path)) != 0)
            {
                set_detail(detail, detail_cap,
                           "cannot resolve asset: master128_system_rom");
                bbc_machine_destroy(machine);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            rom = read_asset_file(path, &size);
            if (rom == NULL ||
                bbc_machine_load_system_rom(machine, rom, size) != 0)
            {
                free(rom);
                set_detail(detail, detail_cap,
                           "cannot load system ROM image");
                bbc_machine_destroy(machine);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            free(rom);
            if (size == BBC_MACHINE_ROM_SIZE)
            {
                static const struct
                {
                    const char *name;
                    int slot;
                } partial_slots[] = {
                    {"roms_basic4_1984_acorn_rom", 12},
                    {"roms_terminal_1984_acorn_rom", 15}
                };
                for (size_t i = 0;
                     i < sizeof(partial_slots) / sizeof(partial_slots[0]);
                     i++)
                {
                    char companion[768];
                    uint8_t *part;
                    size_t part_size = 0;

                    if (asset_path(asset_user, partial_slots[i].name,
                                   companion, sizeof(companion)) != 0)
                    {
                        continue;
                    }
                    part = read_asset_file(companion, &part_size);
                    if (part != NULL &&
                        part_size == BBC_MACHINE_ROM_SIZE)
                    {
                        (void)bbc_machine_set_slot_rom(
                            machine, partial_slots[i].slot, part, part_size);
                    }
                    free(part);
                }
            }
        }
    }
    result = configure_profile(machine, scenario, asset_path, asset_user,
                               detail, detail_cap);
    if (result != BBC_SCENARIO_EXEC_PASS)
    {
        bbc_machine_destroy(machine);
        return result;
    }
    for (size_t i = 0; i < scenario->step_count; i++)
    {
        result = run_step(machine, &scenario->steps[i], i, scenario,
                          &cycles_used, asset_path, asset_user, detail,
                          detail_cap);
        if (result != BBC_SCENARIO_EXEC_PASS)
        {
            bbc_machine_destroy(machine);
            return result;
        }
    }
    if (detail != NULL && detail_cap > 0)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "scenario passed (%zu steps, %llu fields)",
                           scenario->step_count,
                           (unsigned long long)((cycles_used +
                                                 BBC_MACHINE_FIELD_CYCLES - 1u) /
                                                BBC_MACHINE_FIELD_CYCLES));
    }
    bbc_machine_destroy(machine);
    return BBC_SCENARIO_EXEC_PASS;
}
