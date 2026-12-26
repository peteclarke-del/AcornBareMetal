#ifndef BBC_VERSION_H
#define BBC_VERSION_H

/* The kernel carries its build id after this marker; tools find the marker in
 * the image to learn which build a kernel file is. */
#define BBC_BUILD_MARKER "ACORNBUILD:"
#define BBC_BUILD_MARKER_LEN 11

#ifdef __cplusplus
extern "C" {
#endif

extern const char bbc_build_id[];

#ifdef __cplusplus
}
#endif

#endif
