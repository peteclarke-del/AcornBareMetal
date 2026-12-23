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
