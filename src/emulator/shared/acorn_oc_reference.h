#ifndef ACORN_OC_REFERENCE_H
#define ACORN_OC_REFERENCE_H

/* Test builds (-DACORN_OC_REFERENCE) keep the overclock extra-tick path as it
 * was before it was slimmed. While acorn_oc_reference is set the machines run
 * it, so a test can compare the two state for state. Product builds have
 * neither the variable nor the old path. */
#ifdef ACORN_OC_REFERENCE
extern int acorn_oc_reference;
#endif

#endif
