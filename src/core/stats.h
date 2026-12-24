// stats: the vocabulary every part of the app shares: what is measured, and the latest
// reading of it. Fractions run from 0 to 1, rates are bytes per second.
#pragma once
#include <stdint.h>

typedef enum { M_CPU, M_GPU, M_MEMORY, M_NETWORK, M_DISK, M_POWER, M_TEMPERATURE, M_BATTERY, M_COUNT } metric_t;
#define PAGE_COUNT 6  // the first six have a page in the panel; the rest are menu bar tiles only

#define MAX_CORES 64
#define MAX_CLUSTERS 3
#define MAX_FANS 4
#define MAX_ACCESSORIES 4
#define MAX_DRIVES 4

#define LONG_GAP 150  // seconds without a reading: the Mac slept, and what was before says nothing about now
#define TOO_SOON 0.2  // seconds; over less than that a rate says little, and its peak would stay in the history

typedef struct {
    // CPU
    float cpu, cpu_user, cpu_system;
    int cores, clusters;
    float core[MAX_CORES];
    uint8_t cluster[MAX_CORES];              // index into cluster_name, fastest first
    char cluster_name[MAX_CLUSTERS][16];     // "Super", "Performance", "Efficiency"

    // GPU
    int has_gpu;
    float gpu;
    uint64_t gpu_memory;  // bytes in use

    // Memory, bytes
    uint64_t mem_total, mem_used, mem_app, mem_wired, mem_compressed, mem_cached, swap_used;
    int mem_pressure;  // 1 normal, 2 warning, 4 critical

    // Network: the interface that carries the default route
    int online;
    double net_in, net_out;
    char interface[16], network[32], address[48];  // "en0", "Wi-Fi", "192.168.1.20"

    // Startup disk, bytes
    uint64_t disk_total, disk_free;
    uint64_t disk_purgeable;  // what macOS would delete to make room; Finder counts it as available
    int disk_unsure;          // 1 until macOS has said how much that is: too early to worry anybody
    double disk_read, disk_write;

    // External drives
    int drives;  // may be more than there is room for below
    struct { char name[64]; uint64_t total, free; } drive[MAX_DRIVES];

    // Sensors; 0: not available
    float watts;               // whole system
    float cpu_temp, gpu_temp;  // degrees Celsius
    int fans;
    float fan_rpm[MAX_FANS], fan_max[MAX_FANS];  // max 0: unknown

    // Battery
    int has_battery, charging, plugged_in;
    int battery_minutes;     // until empty or full, -1 unknown
    float battery;
    float battery_health;    // of the design capacity, 0 unknown
    int battery_cycles;
    int accessories;         // Bluetooth devices that report a battery
    struct { char name[40]; float level; } accessory[MAX_ACCESSORIES];
} snapshot_t;
