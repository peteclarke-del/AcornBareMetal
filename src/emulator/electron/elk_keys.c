#include "elk_keys.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct
{
    uint8_t key;
    char plain;
    char shifted;
} cell_t;

static char lower_case(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

/* Printable keys. Letters have no shifted entry: they are 'A' to 'Z' with
 * caps lock deciding the case. */
static const cell_t k_cells[] = {
    {3, ' ', 0},   {0, 0, '|'},   {1, 0, '['},   {4, 0, '^'},   {5, 0, '_'},
    {8, '-', '='}, {10, ':', '*'}, {12, '0', '@'}, {13, 'P', 0},  {14, ';', '+'},
    {15, '/', '?'}, {16, '9', ')'}, {17, 'O', 0},  {18, 'L', 0},  {19, '.', '>'},
    {20, '8', '('}, {21, 'I', 0},  {22, 'K', 0},  {23, ',', '<'}, {24, '7', '\''},
    {25, 'U', 0},  {26, 'J', 0},  {27, 'M', 0},  {28, '6', '&'}, {29, 'Y', 0},
    {30, 'H', 0},  {31, 'N', 0},  {32, '5', '%'}, {33, 'T', 0},  {34, 'G', 0},
    {35, 'B', 0},  {36, '4', '$'}, {37, 'R', 0},  {38, 'F', 0},  {39, 'V', 0},
    {40, '3', '#'}, {41, 'E', 0},  {42, 'D', 0},  {43, 'C', 0},  {44, '2', '"'},
    {45, 'W', 0},  {46, 'S', 0},  {47, 'X', 0},  {48, '1', '!'}, {49, 'Q', 0},
    {50, 'A', 0},  {51, 'Z', 0}};

static const struct
{
    const char *name;
    int key;
} k_names[] = {
    {"return", ELK_KEY_RETURN}, {"enter", ELK_KEY_RETURN},
    {"space", ELK_KEY_SPACE},   {"shift", ELK_KEY_SHIFT},
    {"ctrl", ELK_KEY_CTRL},     {"control", ELK_KEY_CTRL},
    {"escape", ELK_KEY_ESCAPE}, {"esc", ELK_KEY_ESCAPE},
    {"caps", ELK_KEY_CAPS},     {"capslock", ELK_KEY_CAPS},
    {"func", ELK_KEY_CAPS},     {"delete", ELK_KEY_DELETE},
    {"backspace", ELK_KEY_DELETE}, {"copy", ELK_KEY_COPY},
    {"right", 0},               {"left", 4},
    {"down", 5},                {"up", 9},
    {"break", -1}};

int elk_key_by_name(const char *name)
{
    char lower[16];
    size_t i;

    for (i = 0; name[i] != '\0' && i + 1 < sizeof(lower); i++)
    {
        lower[i] = lower_case(name[i]);
    }
    lower[i] = '\0';
    if (name[i] != '\0')
    {
        return ELK_KEY_NONE;
    }
    for (i = 0; i < sizeof(k_names) / sizeof(k_names[0]); i++)
    {
        if (strcmp(lower, k_names[i].name) == 0)
        {
            return k_names[i].key;
        }
    }
    if (lower[1] == '\0')
    {
        int shift;

        return elk_key_by_char((char)(lower[0] >= 'a' && lower[0] <= 'z' ? lower[0] - 32 : lower[0]), &shift);
    }
    return ELK_KEY_NONE;
}

int elk_key_by_char(char ch, int *shift)
{
    *shift = 0;
    if (ch == '\r' || ch == '\n')
    {
        return ELK_KEY_RETURN;
    }
    for (size_t i = 0; i < sizeof(k_cells) / sizeof(k_cells[0]); i++)
    {
        if (k_cells[i].plain == ch && ch != 0)
        {
            return k_cells[i].key;
        }
        if (k_cells[i].shifted == ch && ch != 0)
        {
            *shift = 1;
            return k_cells[i].key;
        }
    }
    return ELK_KEY_NONE;
}

static const struct
{
    uint8_t ikn;
    char ch;
} k_bbc[] = {
    {0x62, ' '}, {0x66, ','}, {0x17, '-'}, {0x67, '.'}, {0x68, '/'},
    {0x27, '0'}, {0x30, '1'}, {0x31, '2'}, {0x11, '3'}, {0x12, '4'},
    {0x13, '5'}, {0x34, '6'}, {0x24, '7'}, {0x15, '8'}, {0x26, '9'},
    {0x48, ':'}, {0x57, ';'}, {0x41, 'A'}, {0x64, 'B'}, {0x52, 'C'},
    {0x32, 'D'}, {0x22, 'E'}, {0x43, 'F'}, {0x53, 'G'}, {0x54, 'H'},
    {0x25, 'I'}, {0x45, 'J'}, {0x46, 'K'}, {0x56, 'L'}, {0x65, 'M'},
    {0x55, 'N'}, {0x36, 'O'}, {0x37, 'P'}, {0x10, 'Q'}, {0x33, 'R'},
    {0x51, 'S'}, {0x23, 'T'}, {0x35, 'U'}, {0x21, 'W'}, {0x42, 'X'},
    {0x44, 'Y'}, {0x61, 'Z'}, {0x63, 'V'}};

static const struct
{
    uint8_t ikn;
    int key;
} k_bbc_special[] = {
    {0x00, ELK_KEY_SHIFT}, {0x01, ELK_KEY_CTRL},  {0x70, ELK_KEY_ESCAPE},
    {0x49, ELK_KEY_RETURN}, {0x59, ELK_KEY_DELETE}, {0x69, ELK_KEY_COPY},
    {0x40, ELK_KEY_CAPS},  {0x19, 4},             {0x79, 0},
    {0x39, 9},             {0x29, 5}};

int elk_key_from_bbc_ikn(int ikn)
{
    int shift;

    if (ikn == 0x100)
    {
        return ELK_KEY_BREAK;
    }
    for (size_t i = 0; i < sizeof(k_bbc) / sizeof(k_bbc[0]); i++)
    {
        if (k_bbc[i].ikn == ikn)
        {
            return elk_key_by_char(k_bbc[i].ch, &shift);
        }
    }
    for (size_t i = 0; i < sizeof(k_bbc_special) / sizeof(k_bbc_special[0]);
         i++)
    {
        if (k_bbc_special[i].ikn == ikn)
        {
            return k_bbc_special[i].key;
        }
    }
    return ELK_KEY_NONE;
}
