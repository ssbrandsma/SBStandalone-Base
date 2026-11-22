#ifndef SBUPNP_NETIF_H
#define SBUPNP_NETIF_H
#include <stddef.h>
int sbupnp_interface_allowed(const char *name, unsigned flags, const char *ipv4);
int sbupnp_choose_interface(const char *requested, char *name, size_t capacity);
#define SBUPNP_IFACE_MAX_FAILURES 12
/* Consecutive-failure accounting for the 5s interface presence check.
 * present!=0 resets; returns nonzero exactly when the daemon must exit
 * for supervisor restart instead of wedging in place. */
int sbupnp_iface_account(unsigned *failures, int present);
#endif
