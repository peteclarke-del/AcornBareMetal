#ifndef BBC_CIRCLE_BOOT_SCREEN_H
#define BBC_CIRCLE_BOOT_SCREEN_H

/* The boot screen: a text-art owl and one status line, drawn straight into
 * the frame buffer while the kernel starts and the first machine is built.
 * While it is up the console text goes to the status line instead of
 * scrolling over the owl. bbc_boot_end() clears the screen; whatever draws
 * next, or any text for an error that stops the boot, starts clean. */

class CScreenDevice;

void bbc_boot_show(CScreenDevice *screen);

/* Replace the status line with the first line of text. */
void bbc_boot_status(const char *text);

/* Wait until the owl has been up for ms milliseconds, letting other tasks
 * run. A display takes a few seconds to lock to a new mode, and a fast boot
 * would otherwise finish before the owl is seen. */
void bbc_boot_hold(unsigned ms);

/* Whether the owl is on screen. */
int bbc_boot_active(void);

/* Take the owl down. Does nothing if it is not up. */
void bbc_boot_end(void);

#endif
