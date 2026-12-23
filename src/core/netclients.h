// netclients: network traffic of every process, from the framework behind nettop. macOS
// has no public way to ask. If the framework ever changes, the list just stays empty.
#pragma once
#include <sys/types.h>

typedef struct { pid_t pid; float in, out; } net_client_t;  // bytes per second

// A process can have several connections. The first call after opening only takes stock.
// Waits for an answer, some 10 ms.
int net_clients(double now, net_client_t *out, int max);
void net_clients_close(void);
