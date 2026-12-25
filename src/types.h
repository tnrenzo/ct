#ifndef TYPES_H
#define TYPES_H

#include <stdint.h>

typedef struct {
    uint64_t memory_max;
    uint64_t memory_swap_max;
    uint64_t cpu_max;
    uint64_t pids_max;
    uint64_t io_max;
} cgroup_limits;

typedef struct {
    int   uid;
    int   gid;
    char **argv;
    char **envp;
    char *hostname;
    char *cwd;
    char *rootfs_path;
    char *cgroup_path;
    char *oci_config;
    cgroup_limits limits;
} ctconfig;

#endif
