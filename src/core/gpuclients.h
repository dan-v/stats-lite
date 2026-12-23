// gpuclients: how much of the GPU every process uses, from the driver's own bookkeeping.
#pragma once
#include <sys/types.h>

typedef struct { pid_t pid; float share; } gpu_client_t;

// A process can hold several clients. The first call after opening only takes stock.
// use: what the whole GPU is doing, to notice work by clients that were idle so far.
int gpu_clients(double now, float use, gpu_client_t *out, int max);
void gpu_clients_close(void);
