#ifndef CTL_HOST_CARD_H
#define CTL_HOST_CARD_H

#include "ctl_ops.h"

/* A directory standing in for the card. */
extern const ctl_card_ops_t ctl_host_card;
void ctl_host_card_root(const char *root);

#endif
