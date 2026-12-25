#ifndef YAZE_HOST_H
#define YAZE_HOST_H

/* How the simulator's run loop is bounded: simz80_execute(n) runs n
 * instructions, counted down in yaze_left. */
extern int yaze_left;

#define tubeUseCycles(n)
#define tubeContinueRunning() (--yaze_left > 0)

#endif
