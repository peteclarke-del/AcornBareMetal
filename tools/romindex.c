/* Write the ROM index of a card to standard output. Each line of the manifest
 * file is "card path<TAB>source file": the ROM as the card will hold it and
 * where its bytes are now. Files that are not ROM images are left out. */
#include "bbc_romindex.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char sources[4096][2][BBC_ROMSCAN_PATH * 2];
static int source_count;

static int read_source(void *context, const char *path, uint8_t *buf,
                       size_t cap, size_t *len)
{
    (void)context;
    for (int i = 0; i < source_count; i++)
    {
        if (strcmp(sources[i][0], path) == 0)
        {
            FILE *f = fopen(sources[i][1], "rb");

            if (f == NULL)
            {
                return -1;
            }
            *len = fread(buf, 1, cap, f);
            fclose(f);
            return 0;
        }
    }
    return -1;
}

int main(int argc, char **argv)
{
    char line[BBC_ROMSCAN_PATH * 4];
    static bbc_romscan_t scan;
    static char text[1u << 20];
    FILE *manifest;
    size_t n;

    if (argc != 2 || (manifest = fopen(argv[1], "r")) == NULL)
    {
        fprintf(stderr, "usage: romindex manifest\n");
        return 2;
    }
    while (source_count < 4096 && fgets(line, sizeof(line), manifest) != NULL)
    {
        char *tab = strchr(line, '\t');

        line[strcspn(line, "\r\n")] = '\0';
        if (tab == NULL || (size_t)(tab - line) >= sizeof(sources[0][0]) ||
            strlen(tab + 1) >= sizeof(sources[0][1]))
        {
            continue;
        }
        *tab = '\0';
        strcpy(sources[source_count][0], line);
        strcpy(sources[source_count][1], tab + 1);
        source_count++;
    }
    fclose(manifest);
    for (int i = 0; i < source_count; i++)
    {
        (void)bbc_romscan_add_path(&scan, read_source, NULL, sources[i][0]);
    }
    n = bbc_romindex_format(&scan, text, sizeof(text));
    if (n >= sizeof(text))
    {
        fprintf(stderr, "romindex: too many ROMs\n");
        return 1;
    }
    fwrite(text, 1, n, stdout);
    return 0;
}
