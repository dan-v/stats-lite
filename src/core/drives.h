// drives: the volumes on what is plugged in from outside (USB, Thunderbolt, SD cards), and how
// much of them is free. It never waits for a drive, and has no work for one that sleeps.
#pragma once
#include "stats.h"
#include <IOKit/IOKitLib.h>

int drives_read(snapshot_t *s);
io_registry_entry_t drives_driver(const char *device);  // the one that counts the bytes of "disk3s1", 0: none. To be released
