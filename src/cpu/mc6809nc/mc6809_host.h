#ifndef MC6809_HOST_H
#define MC6809_HOST_H

/* How the simulator's run loop is bounded: mc6809nc_execute runs
 * mc6809_left instructions. A wait state asks for 0xFFFF cycles at once;
 * that is ignored, as the instruction count is the bound. */
extern int mc6809_left;

#define tubeUseCycles(n)
#define tubeContinueRunning() (--mc6809_left > 0)

#endif
