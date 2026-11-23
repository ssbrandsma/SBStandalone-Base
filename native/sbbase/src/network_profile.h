#ifndef SB_NETWORK_PROFILE_H
#define SB_NETWORK_PROFILE_H
#include <string.h>

/* Keep the native Baby network admission aligned with NetworkProfile.lua.
 * The remaining firmware metadata follows the first line and is not a profile.
 */
static inline int sb_network_baby_allowed(const char *board, const char *firmware)
{
    if (!board || !firmware || !strstr(board, "Logitech MX25 Baby Board")) return 0;
    const char *profiles[] = {"7.7.3 r16676", "9.0.2 r17160"};
    for (unsigned i = 0; i < sizeof profiles / sizeof profiles[0]; i++) {
        size_t n = strlen(profiles[i]);
        if (!strncmp(firmware, profiles[i], n) &&
            (!firmware[n] || firmware[n] == '\n' || firmware[n] == '\r')) return 1;
    }
    return 0;
}
#endif
