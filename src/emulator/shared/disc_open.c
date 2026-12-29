#include "disc_open.h"

#include <string.h>

#include "disc_fsd.h"
#include "disc_hfe.h"

int disc_open_tracks(disc_image_t *img, uint8_t *data, size_t size)
{
    if (data == NULL || size < 8u)
    {
        return DISC_OPEN_NOT_TRACKS;
    }
    /* A DFS disc title can start with these letters, so a sector image is
     * taken for a track image only if the whole file reads as one. */
    if ((memcmp(data, "HXCPICFE", 8) == 0 || memcmp(data, "HXCHFEV3", 8) == 0))
    {
        return disc_hfe_open(img, data, size);
    }
    if (memcmp(data, "FSD", 3) == 0 && disc_fsd_open(img, data, size) == 0)
    {
        return 0;
    }
    return DISC_OPEN_NOT_TRACKS;
}
