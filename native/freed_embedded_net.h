#ifndef FREED_EMBEDDED_NET_H
#define FREED_EMBEDDED_NET_H

#include <stddef.h>
#include <stdint.h>

/* Read-only process-lifetime storage. External-only builds return NULL / 0. */
const uint8_t *freed_embedded_net_data(void);
size_t freed_embedded_net_size(void);

#endif /* FREED_EMBEDDED_NET_H */
