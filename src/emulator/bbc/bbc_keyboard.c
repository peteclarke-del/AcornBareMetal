#include "bbc_machine_internal.h"

#include <string.h>

/* Three keys at the corners of a rectangle of the matrix make the fourth
 * read as down. SHIFT and CTRL (row 0) have their own wires and take no part. */
static void key_ghost_update(bbc_machine_t *m)
{
    int r, r2, c, c2;

    memset(m->key_ghost, 0, sizeof(m->key_ghost));
    if (m->key_ghosting == 0)
    {
        return;
    }
    for (r = 1; r < 8; r++)
    {
        for (r2 = r + 1; r2 < 8; r2++)
        {
            for (c = 0; c < 16; c++)
            {
                for (c2 = c + 1; c2 < 16; c2++)
                {
                    uint8_t *k[4] = {&m->key_matrix[r][c], &m->key_matrix[r][c2],
                                     &m->key_matrix[r2][c], &m->key_matrix[r2][c2]};
                    uint8_t *g[4] = {&m->key_ghost[r][c], &m->key_ghost[r][c2],
                                     &m->key_ghost[r2][c], &m->key_ghost[r2][c2]};
                    int down = (*k[0] != 0) + (*k[1] != 0) + (*k[2] != 0) +
                               (*k[3] != 0);
                    int i;

                    if (down != 3)
                    {
                        continue;
                    }
                    for (i = 0; i < 4; i++)
                    {
                        if (*k[i] == 0u)
                        {
                            *g[i] = 1u;
                        }
                    }
                }
            }
        }
    }
}

void bbc_machine_set_key_ghosting(bbc_machine_t *m, int on)
{
    m->key_ghosting = on != 0;
    key_ghost_update(m);
}

void bbc_key_events_run(bbc_machine_t *m)
{
    keyq_event_t event;

    while (keyq_pop_due(&m->keyq, m->cycles, &event))
    {
        m->key_matrix[(event.key >> 4) & 7][event.key & 15] = event.down;
        if (m->key_ghosting != 0)
        {
            key_ghost_update(m);
        }
        /* The encoder raises CA2 for a key going down in autoscan, not for a
         * release, and SHIFT and CTRL (row 0) are not scanned. In manual
         * scan only the column write does. */
        if (event.down != 0 && (event.key & 0x70u) != 0u &&
            (m->system_rom_active == 0 || m->via_latch[3] != 0u))
        {
            m->sysvia.ifr |= 0x01u;
        }
    }
}

typedef struct
{
    char ch;
    uint8_t ikn;
    uint8_t shift;
} bbc_key_map_t;

static const bbc_key_map_t key_char_map[] = {
    {' ', 0x62u, 0u}, {'!', 0x30u, 1u}, {'"', 0x31u, 1u},
    {'#', 0x11u, 1u}, {'$', 0x12u, 1u}, {'%', 0x13u, 1u},
    {'&', 0x34u, 1u}, {'\'', 0x24u, 1u}, {'(', 0x15u, 1u},
    {')', 0x26u, 1u}, {'*', 0x48u, 1u}, {'+', 0x57u, 1u},
    {',', 0x66u, 0u}, {'-', 0x17u, 0u}, {'.', 0x67u, 0u},
    {'/', 0x68u, 0u}, {'0', 0x27u, 0u}, {'1', 0x30u, 0u},
    {'2', 0x31u, 0u}, {'3', 0x11u, 0u}, {'4', 0x12u, 0u},
    {'5', 0x13u, 0u}, {'6', 0x34u, 0u}, {'7', 0x24u, 0u},
    {'8', 0x15u, 0u}, {'9', 0x26u, 0u}, {':', 0x48u, 0u},
    {';', 0x57u, 0u}, {'<', 0x66u, 1u}, {'=', 0x17u, 1u},
    {'>', 0x67u, 1u}, {'?', 0x68u, 1u}, {'@', 0x47u, 0u},
    {'A', 0x41u, 1u}, {'B', 0x64u, 1u}, {'C', 0x52u, 1u},
    {'D', 0x32u, 1u}, {'E', 0x22u, 1u}, {'F', 0x43u, 1u},
    {'G', 0x53u, 1u}, {'H', 0x54u, 1u}, {'I', 0x25u, 1u},
    {'J', 0x45u, 1u}, {'K', 0x46u, 1u}, {'L', 0x56u, 1u},
    {'M', 0x65u, 1u}, {'N', 0x55u, 1u}, {'O', 0x36u, 1u},
    {'P', 0x37u, 1u}, {'Q', 0x10u, 1u}, {'R', 0x33u, 1u},
    {'S', 0x51u, 1u}, {'T', 0x23u, 1u}, {'U', 0x35u, 1u},
    {'V', 0x63u, 1u}, {'W', 0x21u, 1u}, {'X', 0x42u, 1u},
    {'Y', 0x44u, 1u}, {'Z', 0x61u, 1u}, {'a', 0x41u, 0u},
    {'b', 0x64u, 0u}, {'c', 0x52u, 0u}, {'d', 0x32u, 0u},
    {'e', 0x22u, 0u}, {'f', 0x43u, 0u}, {'g', 0x53u, 0u},
    {'h', 0x54u, 0u}, {'i', 0x25u, 0u}, {'j', 0x45u, 0u},
    {'k', 0x46u, 0u}, {'l', 0x56u, 0u}, {'m', 0x65u, 0u},
    {'n', 0x55u, 0u}, {'o', 0x36u, 0u}, {'p', 0x37u, 0u},
    {'q', 0x10u, 0u}, {'r', 0x33u, 0u}, {'s', 0x51u, 0u},
    {'t', 0x23u, 0u}, {'u', 0x35u, 0u}, {'v', 0x63u, 0u},
    {'w', 0x21u, 0u}, {'x', 0x42u, 0u}, {'y', 0x44u, 0u},
    {'z', 0x61u, 0u}, {'[', 0x38u, 0u}, {'\\', 0x78u, 0u},
    {']', 0x58u, 0u}, {'^', 0x18u, 0u}, {'_', 0x28u, 0u},
    {'`', 0x28u, 1u}, {'{', 0x38u, 1u}, {'|', 0x78u, 1u},
    {'}', 0x58u, 1u}, {'~', 0x18u, 1u}
};

static int lookup_char_key(char ch, uint8_t *ikn, int *shift)
{
    size_t i;

    if (ch == '\r' || ch == '\n')
    {
        *ikn = 0x49u;
        *shift = 0;
        return 0;
    }
    for (i = 0; i < sizeof(key_char_map) / sizeof(key_char_map[0]); i++)
    {
        if (key_char_map[i].ch == ch)
        {
            *ikn = key_char_map[i].ikn;
            *shift = key_char_map[i].shift != 0u;
            return 0;
        }
    }
    return -1;
}

static int lookup_named_key(const char *name, uint8_t *ikn)
{
    if (strcmp(name, "return") == 0 || strcmp(name, "enter") == 0)
    {
        *ikn = 0x49u;
    }
    else if (strcmp(name, "space") == 0)
    {
        *ikn = 0x62u;
    }
    else if (strcmp(name, "shift") == 0)
    {
        *ikn = 0x00u;
    }
    else if (strcmp(name, "ctrl") == 0 || strcmp(name, "control") == 0)
    {
        *ikn = 0x01u;
    }
    else if (strcmp(name, "escape") == 0 || strcmp(name, "esc") == 0)
    {
        *ikn = 0x70u;
    }
    else if (strcmp(name, "tab") == 0)
    {
        *ikn = 0x60u;
    }
    else if (strcmp(name, "delete") == 0 || strcmp(name, "backspace") == 0)
    {
        *ikn = 0x59u;
    }
    else if (strcmp(name, "copy") == 0)
    {
        *ikn = 0x69u;
    }
    else if (strcmp(name, "caps_lock") == 0 || strcmp(name, "capslock") == 0)
    {
        *ikn = 0x40u;
    }
    else if (strcmp(name, "shift_lock") == 0 || strcmp(name, "shiftlock") == 0)
    {
        *ikn = 0x50u;
    }
    else if (strcmp(name, "left") == 0)
    {
        *ikn = 0x19u;
    }
    else if (strcmp(name, "right") == 0)
    {
        *ikn = 0x79u;
    }
    else if (strcmp(name, "up") == 0)
    {
        *ikn = 0x39u;
    }
    else if (strcmp(name, "down") == 0)
    {
        *ikn = 0x29u;
    }
    else if (name[0] == 'f' && name[1] >= '0' && name[1] <= '9' &&
             (name[2] == '\0' || strcmp(name, "f10") == 0))
    {
        /* f0 to f9; f10 is f0, where a PC keyboard has it. */
        static const uint8_t fkeys[10] = {0x20u, 0x71u, 0x72u, 0x73u, 0x14u,
                                          0x74u, 0x75u, 0x16u, 0x76u, 0x77u};

        *ikn = fkeys[name[2] == '\0' ? name[1] - '0' : 0];
    }
    else if (name[0] != '\0' && name[1] == '\0')
    {
        int shift;
        return lookup_char_key(name[0], ikn, &shift);
    }
    else
    {
        return -1;
    }
    return 0;
}

static void queue_key_abs(bbc_machine_t *m, uint64_t due, uint8_t ikn,
                          int down)
{
    (void)keyq_push(&m->keyq, due, ikn, down);
}

static uint64_t key_next_time(bbc_machine_t *m, uint64_t delay)
{
    uint64_t base = m->key_next_cycle;

    if (base < m->cycles)
    {
        base = m->cycles;
    }
    base += delay;
    m->key_next_cycle = base;
    return base;
}

int bbc_machine_key_named(bbc_machine_t *machine, const char *key, int down)
{
    uint8_t ikn;
    uint64_t hold = 2500u;

    if (machine == NULL || key == NULL ||
        lookup_named_key(key, &ikn) != 0)
    {
        return -1;
    }
    if (machine->system_rom_active != 0)
    {
        /* MOS latches a key on one 100 Hz timer tick and translates it on
         * the next, so keep the key down for at least two timer ticks. */
        hold = 50000u;
    }
    if (down != 0)
    {
        queue_key_abs(machine, key_next_time(machine, 500u), ikn, 1);
        queue_key_abs(machine, key_next_time(machine, hold), ikn, 0);
        if (machine->system_rom_active != 0)
        {
            /* Same gap as typed text: MOS misses a key pressed straight
             * after this release. */
            (void)key_next_time(machine, hold);
        }
    }
    else
    {
        queue_key_abs(machine, key_next_time(machine, 500u), ikn, 0);
    }
    return 0;
}

int bbc_machine_key(bbc_machine_t *machine, int ikn, int down)
{
    uint64_t due;

    if (machine == NULL || ikn < 0 || ikn > 0x7F)
    {
        return -1;
    }
    due = machine->cycles;
    if (machine->key_live_due > due)
    {
        due = machine->key_live_due;
    }
    if (down != 0)
    {
        machine->key_down_at[ikn] = due;
    }
    else if (machine->key_down_at[ikn] + BBC_KEY_MIN_HOLD > due)
    {
        due = machine->key_down_at[ikn] + BBC_KEY_MIN_HOLD;
    }
    machine->key_live_due = due;
    queue_key_abs(machine, due, (uint8_t)ikn, down);
    return 0;
}

int bbc_machine_type_text(bbc_machine_t *machine, const char *text)
{
    size_t i;
    int system_rom;
    uint64_t press_delay;
    uint64_t shift_delay;
    uint64_t hold;
    uint64_t shift_release_delay;
    uint64_t gap;

    if (machine == NULL || text == NULL)
    {
        return -1;
    }
    system_rom = machine->system_rom_active != 0;
    press_delay = system_rom ? 500u : 400u;
    shift_delay = system_rom ? 500u : 800u;
    hold = system_rom ? 50000u : 2000u;
    shift_release_delay = system_rom ? 1000u : 600u;
    gap = system_rom ? 50000u : 0u;
    for (i = 0; text[i] != '\0'; i++)
    {
        uint8_t ikn;
        int shift;

        if (lookup_char_key(text[i], &ikn, &shift) != 0)
        {
            continue;
        }
        if (system_rom != 0)
        {
            int caps = (machine->base[0x025A] & 0x10u) == 0u;
            int shift_lock = (machine->base[0x025A] & 0x20u) == 0u;
            int letter = (text[i] >= 'A' && text[i] <= 'Z') ||
                         (text[i] >= 'a' && text[i] <= 'z');

            if (caps != 0 && letter != 0)
            {
                shift ^= 1;
            }
            if (shift_lock != 0)
            {
                shift ^= 1;
            }
        }
        if (shift != 0)
        {
            queue_key_abs(machine, key_next_time(machine, 400u), 0x00u, 1);
            queue_key_abs(machine, key_next_time(machine, shift_delay), ikn, 1);
            queue_key_abs(machine, key_next_time(machine, hold), ikn, 0);
            queue_key_abs(machine, key_next_time(machine, shift_release_delay),
                          0x00u, 0);
        }
        else
        {
            queue_key_abs(machine, key_next_time(machine, press_delay), ikn, 1);
            queue_key_abs(machine, key_next_time(machine, hold), ikn, 0);
        }
        if (gap != 0u)
        {
            (void)key_next_time(machine, gap);
        }
    }
    return 0;
}

int bbc_machine_key_number(const char *name)
{
    uint8_t ikn;

    return name != NULL && lookup_named_key(name, &ikn) == 0 ? (int)ikn : -1;
}

int bbc_machine_key_down(const bbc_machine_t *machine, int ikn)
{
    return machine != NULL && ikn >= 0 && ikn <= 0x7F &&
           bbc_key_is_down(machine, ikn);
}

uint32_t bbc_machine_disc_commands(const bbc_machine_t *machine)
{
    return machine == NULL ? 0u
                           : machine->fdc.commands + machine->wdc.commands +
                                 (machine->mmc_attached ? machine->mmc_card.io_count
                                                        : 0u);
}

int bbc_machine_keys_pending(const bbc_machine_t *machine)
{
    if (machine == NULL)
    {
        return 0;
    }
    return keyq_pending(&machine->keyq) ||
           machine->cycles < machine->key_next_cycle;
}
