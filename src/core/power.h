// power: watts, temperatures and fans from the system controller (SMC), and batteries.
// Each function reads one thing into the snapshot and returns 0 if this Mac does not have
// it. An SMC read is a round trip to another processor, the most expensive one we make.
#pragma once
#include "stats.h"

int power_watts(snapshot_t *s);     // the whole system
int power_cpu_temp(snapshot_t *s);  // average of a few sensors spread over the cores
int power_gpu_temp(snapshot_t *s);
int power_fans(snapshot_t *s);
int power_battery(snapshot_t *s);
int power_detail(double now, snapshot_t *s);  // battery health and cycles, accessories
int power_news(void);               // the battery's health has just become known
