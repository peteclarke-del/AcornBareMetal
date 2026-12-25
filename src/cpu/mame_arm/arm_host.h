#ifndef ARM_HOST_H
#define ARM_HOST_H

/* How the simulator's run loop is bounded: arm2_execute_run runs arm_left
 * instructions. */
extern int arm_left;

#define tubeUseCycles(n)
#define tubeContinueRunning() (--arm_left > 0)

#endif
