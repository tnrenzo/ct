#define _GNU_SOURCE
#include <stdio.h>
#include <sched.h>
#include <stdlib.h>
#include <unistd.h>

int rootful(void);
int container_init(void *arg);

static const size_t STACK_SIZE = 1024 * 1024;

typedef struct {
    int   uid;
    int   gid;
    char **argv;
    char **envp;
    char *hostname;
    char *rootfs_path;
    char *cgroup_path;
} ctconfig;

int container_init(void *arg) {
    ctconfig *st_arg = arg;
    printf("%d\n", st_arg->uid);
    printf("%s\n", st_arg->cgroup_path);
    fflush(stdout);
    return 0;
}

int rootful(void) {
    int err = 1; // default to unsuccessful return

    ctconfig cfg = {
        .uid = 0,
        .gid = 0,
        .argv = NULL,
        .envp = NULL,
        .hostname = "nstest1",
        .rootfs_path = "/tmp/rootfs01",
        .cgroup_path = "/sys/fs/cgroup/ct/rootfs01",
    };

    char *base_child_buf = malloc(STACK_SIZE);
    if (!base_child_buf) goto exit;

    char *top_child_buf = base_child_buf + STACK_SIZE; // we need the top cause the stack grows downwards, malloc gives bottom
    int flags = CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWIPC;
    int ret = clone(container_init, top_child_buf, flags, &cfg);
    if (ret == -1) {
        perror("clone");
        goto cleanup;
    }

    err = 0;
cleanup:
    free(base_child_buf);
exit:
    return err;
}

int main(void) {
    return rootful();
}

