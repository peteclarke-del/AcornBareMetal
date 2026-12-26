#include "bbc_joy.h"

#include <stddef.h>
#include <string.h>

static const char *const k_button_names[BBC_PAD_BUTTONS] = {
    "a", "b", "x", "y", "lb", "rb", "lt", "rt", "back", "start", "l3", "r3"};

void bbc_joy_config_defaults(bbc_joy_config_t *c)
{
    memset(c, 0, sizeof(*c));
    c->deadzone = 15;
    c->source = BBC_JOY_SRC_BOTH;
    c->fire1 = BBC_PAD_A;
    c->fire2 = BBC_PAD_B;
}

int bbc_joy_button_find(const char *name)
{
    for (int i = 0; i < BBC_PAD_BUTTONS; i++)
    {
        const char *a = name;
        const char *b = k_button_names[i];

        while (*a != '\0' && *b != '\0' &&
               (*a | 0x20) == *b)
        {
            a++;
            b++;
        }
        if (*a == '\0' && *b == '\0')
        {
            return i;
        }
    }
    return -1;
}

const char *bbc_joy_button_name(int button)
{
    return button >= 0 && button < BBC_PAD_BUTTONS ? k_button_names[button]
                                                   : NULL;
}

/* Past the dead zone the travel left is spread over the whole range. */
static int axis(int v, unsigned deadzone)
{
    int dz = (int)(32767u * deadzone / 100u);
    int mag = v < 0 ? -v : v;

    if (mag <= dz)
    {
        return 0;
    }
    mag = (int)((int64_t)(mag - dz) * 32767 / (32767 - dz));
    mag = mag > 32767 ? 32767 : mag;
    return v < 0 ? -mag : mag;
}

static int16_t flip(int v, int invert)
{
    v = invert != 0 ? -v : v;
    return (int16_t)(v > 32767 ? 32767 : v);
}

void bbc_joy_stick_from_pad(const bbc_joy_config_t *c, int port,
                            const bbc_pad_t *pad, joy_stick_t *out)
{
    int x = 0;
    int y = 0;
    int p = port != 0 ? 1 : 0;

    out->buttons = 0;
    if (pad == NULL || pad->present == 0)
    {
        out->x = 0;
        out->y = 0;
        return;
    }
    if (c->source != BBC_JOY_SRC_DPAD)
    {
        x = axis(pad->lx, c->deadzone);
        y = axis(pad->ly, c->deadzone);
    }
    if (c->source != BBC_JOY_SRC_STICK && pad->hat != 0u)
    {
        x = (pad->hat & BBC_PAD_HAT_RIGHT) != 0u ? 32767
            : (pad->hat & BBC_PAD_HAT_LEFT) != 0u ? -32768 : x;
        y = (pad->hat & BBC_PAD_HAT_DOWN) != 0u ? 32767
            : (pad->hat & BBC_PAD_HAT_UP) != 0u ? -32768 : y;
    }
    out->x = flip(x, c->invert_x[p]);
    out->y = flip(y, c->invert_y[p]);
    if (c->fire1 >= 0 && (pad->buttons & (1u << c->fire1)) != 0u)
    {
        out->buttons |= JOY_FIRE1;
    }
    if (c->fire2 >= 0 && (pad->buttons & (1u << c->fire2)) != 0u)
    {
        out->buttons |= JOY_FIRE2;
    }
}

void bbc_joy_keys_defaults(bbc_joy_keys_t *k)
{
    k->up = 0x52;
    k->down = 0x51;
    k->left = 0x50;
    k->right = 0x4F;
    k->fire = 0xE4;     /* right Ctrl */
    k->fire2 = 0xE6;    /* right Alt */
}

static int held(const uint8_t keys[6], uint8_t modifiers, uint8_t usage)
{
    if (usage == 0u)
    {
        return 0;
    }
    if (usage >= 0xE0u && usage <= 0xE7u)
    {
        return (modifiers & (1u << (usage - 0xE0u))) != 0u;
    }
    for (int i = 0; i < 6; i++)
    {
        if (keys[i] == usage)
        {
            return 1;
        }
    }
    return 0;
}

static const struct
{
    uint8_t usage;
    const char *name;
} k_usage_names[] = {
    {0x28, "enter"}, {0x29, "esc"},    {0x2A, "bksp"},   {0x2B, "tab"},
    {0x2C, "space"}, {0x4F, "right"},  {0x50, "left"},   {0x51, "down"},
    {0x52, "up"},    {0xE0, "lctrl"},  {0xE1, "lshift"}, {0xE2, "lalt"},
    {0xE3, "lgui"},  {0xE4, "rctrl"},  {0xE5, "rshift"}, {0xE6, "ralt"},
    {0xE7, "rgui"}};

const char *bbc_joy_usage_name(unsigned usage, char *buf)
{
    if (usage >= 0x04u && usage <= 0x1Du)
    {
        buf[0] = (char)('a' + (usage - 0x04u));
        buf[1] = '\0';
        return buf;
    }
    if (usage >= 0x1Eu && usage <= 0x27u)
    {
        buf[0] = usage == 0x27u ? '0' : (char)('1' + (usage - 0x1Eu));
        buf[1] = '\0';
        return buf;
    }
    if (usage >= 0x3Au && usage <= 0x45u)
    {
        unsigned n = usage - 0x3Au + 1u;
        size_t at = 0;

        buf[at++] = 'f';
        if (n >= 10u)
        {
            buf[at++] = (char)('0' + n / 10u);
        }
        buf[at++] = (char)('0' + n % 10u);
        buf[at] = '\0';
        return buf;
    }
    for (size_t i = 0; i < sizeof(k_usage_names) / sizeof(k_usage_names[0]);
         i++)
    {
        if (k_usage_names[i].usage == usage)
        {
            return k_usage_names[i].name;
        }
    }
    return NULL;
}

static int same_name(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; a++, b++)
    {
        if ((*a | 0x20) != *b)
        {
            return 0;
        }
    }
    return *a == *b;
}

unsigned bbc_joy_usage_find(const char *name)
{
    char buf[BBC_JOY_NAME_MAX];

    for (unsigned u = 1; u < 256u; u++)
    {
        const char *n = bbc_joy_usage_name(u, buf);

        if (n != NULL && same_name(name, n))
        {
            return u;
        }
    }
    return 0;
}

unsigned bbc_joy_usage_next(unsigned usage)
{
    char buf[BBC_JOY_NAME_MAX];

    for (unsigned u = usage + 1u; u < 256u; u++)
    {
        if (bbc_joy_usage_name(u, buf) != NULL)
        {
            return u;
        }
    }
    return 0;
}

int bbc_joy_padkeys_set(bbc_joy_padkeys_t *p, int button, unsigned usage)
{
    for (int i = 0; i < p->count; i++)
    {
        if (p->key[i].button != button)
        {
            continue;
        }
        if (usage == 0u)
        {
            p->count--;
            p->key[i] = p->key[p->count];
            memset(&p->key[p->count], 0, sizeof(p->key[0]));
        }
        else
        {
            p->key[i].usage = (uint8_t)usage;
        }
        return 0;
    }
    if (usage == 0u)
    {
        return 0;
    }
    if (p->count >= BBC_JOY_PADKEYS)
    {
        return -1;
    }
    p->key[p->count].button = (int8_t)button;
    p->key[p->count].usage = (uint8_t)usage;
    p->count++;
    return 0;
}

int bbc_joy_padkeys_usages(const bbc_joy_padkeys_t *p, uint32_t buttons,
                           uint8_t out[BBC_JOY_PADKEYS])
{
    int n = 0;

    for (int i = 0; i < p->count; i++)
    {
        int dup = 0;

        if ((buttons & (1u << p->key[i].button)) == 0u)
        {
            continue;
        }
        for (int j = 0; j < n; j++)
        {
            dup |= out[j] == p->key[i].usage;
        }
        if (dup == 0)
        {
            out[n++] = p->key[i].usage;
        }
    }
    return n;
}

/* Opposite keys together cancel. */
static int16_t direction(int negative, int positive)
{
    return negative == positive ? 0 : (int16_t)(positive != 0 ? 32767 : -32768);
}

void bbc_joy_keys_stick(const bbc_joy_keys_t *k, const uint8_t keys[6],
                        uint8_t modifiers, joy_stick_t *out)
{
    out->x = direction(held(keys, modifiers, k->left),
                       held(keys, modifiers, k->right));
    out->y = direction(held(keys, modifiers, k->up),
                       held(keys, modifiers, k->down));
    out->buttons = (uint8_t)((held(keys, modifiers, k->fire) ? JOY_FIRE1 : 0u) |
                             (held(keys, modifiers, k->fire2) ? JOY_FIRE2
                                                              : 0u));
}

void bbc_joy_keys_strip(const bbc_joy_keys_t *k, uint8_t keys[6],
                        uint8_t *modifiers)
{
    const uint8_t bound[6] = {k->up, k->down, k->left, k->right, k->fire,
                              k->fire2};

    for (int b = 0; b < 6; b++)
    {
        if (bound[b] >= 0xE0u && bound[b] <= 0xE7u)
        {
            *modifiers &= (uint8_t)~(1u << (bound[b] - 0xE0u));
            continue;
        }
        for (int i = 0; i < 6; i++)
        {
            if (bound[b] != 0u && keys[i] == bound[b])
            {
                keys[i] = 0;
            }
        }
    }
}

void bbc_pad_from_hid(bbc_pad_t *pad, uint32_t raw, const int *hats, int nhats)
{
    static const int8_t k_map[] = {
        BBC_PAD_A,    BBC_PAD_B,  BBC_PAD_X,     BBC_PAD_Y,
        BBC_PAD_LB,   BBC_PAD_RB, BBC_PAD_BACK,  BBC_PAD_START,
        BBC_PAD_L3,   BBC_PAD_R3, -1,            -1};
    /* Up, up-right, right, ... up-left. */
    static const uint8_t k_hat[8] = {
        BBC_PAD_HAT_UP,
        BBC_PAD_HAT_UP | BBC_PAD_HAT_RIGHT,
        BBC_PAD_HAT_RIGHT,
        BBC_PAD_HAT_DOWN | BBC_PAD_HAT_RIGHT,
        BBC_PAD_HAT_DOWN,
        BBC_PAD_HAT_DOWN | BBC_PAD_HAT_LEFT,
        BBC_PAD_HAT_LEFT,
        BBC_PAD_HAT_UP | BBC_PAD_HAT_LEFT};

    pad->buttons = 0;
    pad->hat = 0;
    for (unsigned i = 0; i < sizeof(k_map); i++)
    {
        if (k_map[i] >= 0 && ((raw >> i) & 1u) != 0u)
        {
            pad->buttons |= 1u << k_map[i];
        }
    }
    if (nhats > 0 && hats[0] >= 0 && hats[0] < 8)
    {
        pad->hat = k_hat[hats[0]];
    }
}

bbc_joy_nav_key_t bbc_joy_nav(bbc_joy_nav_t *st, const bbc_pad_t *pad,
                              uint64_t now_us, int *start)
{
    uint32_t down = pad->buttons & ~st->buttons;
    bbc_joy_nav_key_t dir = BBC_JOY_NAV_NONE;
    bbc_joy_nav_key_t key = BBC_JOY_NAV_NONE;
    const int half = 16384;

    *start = (down >> BBC_PAD_START) & 1u;
    if ((pad->hat & BBC_PAD_HAT_UP) != 0u || pad->ly < -half)
    {
        dir = BBC_JOY_NAV_UP;
    }
    else if ((pad->hat & BBC_PAD_HAT_DOWN) != 0u || pad->ly > half)
    {
        dir = BBC_JOY_NAV_DOWN;
    }
    else if ((pad->hat & BBC_PAD_HAT_LEFT) != 0u || pad->lx < -half)
    {
        dir = BBC_JOY_NAV_LEFT;
    }
    else if ((pad->hat & BBC_PAD_HAT_RIGHT) != 0u || pad->lx > half)
    {
        dir = BBC_JOY_NAV_RIGHT;
    }
    if (dir != st->dir)
    {
        key = dir;
        st->repeat_at = now_us + BBC_JOY_NAV_DELAY_US;
    }
    else if (dir != BBC_JOY_NAV_NONE && now_us >= st->repeat_at)
    {
        key = dir;
        st->repeat_at = now_us + BBC_JOY_NAV_REPEAT_US;
    }
    st->dir = dir;
    if (*start != 0)
    {
        /* A direction held while the menu was shut must not fire the moment
         * Start opens it: it repeats from here as if just pressed. */
        key = BBC_JOY_NAV_NONE;
        st->repeat_at = now_us + BBC_JOY_NAV_DELAY_US;
    }
    if (key == BBC_JOY_NAV_NONE && (down >> BBC_PAD_A & 1u) != 0u)
    {
        key = BBC_JOY_NAV_ENTER;
    }
    else if (key == BBC_JOY_NAV_NONE && (down >> BBC_PAD_B & 1u) != 0u)
    {
        key = BBC_JOY_NAV_BACK;
    }
    st->buttons = pad->buttons;
    return key;
}
