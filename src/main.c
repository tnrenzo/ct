#define _GNU_SOURCE
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <stdio.h>
#include <sched.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/vfs.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <linux/magic.h>
#include <linux/limits.h>

int rootful(void);
int container_init(void *arg);

static const size_t STACK_SIZE = 1024 * 1024;

typedef char fpath;

typedef struct {
    uint64_t memory_max;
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
    char *rootfs_path;
    char *cgroup_path;
    cgroup_limits limits;
} ctconfig;

int container_init(void *arg) {
    ctconfig *st_arg = arg;
    printf("%d\n", st_arg->uid);
    printf("%s\n", st_arg->cgroup_path);
    fflush(stdout);
    return 0;
}

int cgroup_init(ctconfig *ct) {
    if (mkdir(ct->cgroup_path, 777) == -1) {
        perror("mkdir");
        return 1;
    }

    fpath memory[PATH_MAX];
    snprintf(memory, sizeof memory, "%s%s", ct->cgroup_path, "memory.max");
    int fd_memory_max = open(memory, O_RDWR);
    write(fd_memory_max, (char*)ct->limits.memory_max, sizeof(ct->limits.memory_max));

    return 0;
}

int rootful(void) {
    int err = 1; // default to unsuccessful return

    cgroup_limits limits = {
        .memory_max = 2ULL << 30, // 2GB
    };

    ctconfig cfg = {
        .uid = 0,
        .gid = 0,
        .argv = NULL,
        .envp = NULL,
        .hostname = "ct1",
        .rootfs_path = "/tmp/rootfs01",
        .cgroup_path = "/sys/fs/cgroup/ct",
        .limits     = limits,
    };

    char *base_child_buf = malloc(STACK_SIZE);
    if (!base_child_buf) goto exit;

    char *top_child_buf = base_child_buf + STACK_SIZE; // we need the top cause the stack grows downwards, malloc gives bottom
    int flags = CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWIPC | SIGCHLD;
    int ret = clone(container_init, top_child_buf, flags, &cfg);
    if (ret == -1) {
        perror("clone");
        goto cleanup;
    }

    ret = cgroup_init(&cfg);
    if (ret != 0) goto cleanup;

    err = 0;
cleanup:
    free(base_child_buf);
exit:
    return err;
}

int main(void) {
    return rootful();
}
