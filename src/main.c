#define _GNU_SOURCE
#include <stddef.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sched.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/vfs.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <linux/magic.h>
#include <linux/limits.h>
#include <cjson/cJSON.h>

#include "types.h"

static const size_t STACK_SIZE = 1024 * 1024;

int rootful(int argc, char **argv);
int container(void *arg);
int cgroup_init(ctconfig *ct);
int cgroup_set(ctconfig *ct, const char *controller, uint64_t value);
int cmd_parse(int argc, char **argv, ctconfig *ct);
int oci_parse(const char *config_path, cJSON **cfg);
int oci_set(ctconfig *st_arg, cJSON *cfg);

int container(void *arg) {
    ctconfig *st_arg = arg;

    /* rootfs setup */
    // mark every mount ns as private
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
        perror("mount");
        return 1;
    }
    char *rootfs = st_arg->rootfs_path;
    if (mount(rootfs, rootfs, NULL, MS_REC | MS_BIND, NULL) != 0) {
        perror("mount");
        return 1;
    }
    if (chdir(rootfs) != 0) {
        perror("chdir");
        return 1;
    }
    if (syscall(SYS_pivot_root, ".", ".") != 0) {
        perror("SYS_pivot_root");
        return 1;
    }
    if (umount2(".", MNT_DETACH) != 0) {
        perror("umount2");
        return 1;
    }
    if (chdir("/") != 0) {
        perror("chdir");
        return 1;
    }

    if (st_arg->cwd != NULL && chdir(st_arg->cwd) != 0) {
        perror("chdir cwd");
        return 1;
    }

    if (sethostname(st_arg->hostname, strlen(st_arg->hostname)) != 0) {
        perror("sethostname");
        return 1;
    }

    /* drop privileges last: setgid before setuid, since setuid would make
     * setgid fail for an unprivileged uid */
    if (setgid((gid_t)st_arg->gid) != 0) {
        perror("setgid");
        return 1;
    }
    if (setuid((uid_t)st_arg->uid) != 0) {
        perror("setuid");
        return 1;
    }

    execve(st_arg->argv[0], st_arg->argv, st_arg->envp); // argv[0] is this binary, this one
    perror("execve");   // only reached if execve failed
    return 127;
}

int cgroup_init(ctconfig *ct) {
    if (mkdir(ct->cgroup_path, 0755) == -1 && errno != EEXIST) { // no error on directory exists
        perror("mkdir");
        return 1;
    }
    return 0;
}

int cgroup_set(ctconfig *ct, const char *controller, uint64_t value) {
    char cont_path[PATH_MAX];
    int len = snprintf(cont_path, sizeof cont_path, "%s/%s", ct->cgroup_path, controller);
    if (len < 0) return 1;

    char buf[32];
    ssize_t size = snprintf(buf, sizeof buf, "%llu", (unsigned long long)value); // cast cause uint64_t is different on systems

    int fd = open(cont_path, O_WRONLY);
    if (fd < 0) {
        fprintf(stderr, "cgroup_set: failed to open\n");
        return 2;
    }

    ssize_t n = write(fd, buf, (size_t)size);
    if (n != size) {
        perror("cgroup_set: write: ");
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}

int cmd_parse(int argc, char **argv, ctconfig *ct) {
    int opt;
    while((opt = getopt(argc, argv, "+r:h:c:")) != -1) {
        switch(opt) {
            case 'r': ct->rootfs_path = optarg; break;
            case 'h': ct->hostname = optarg; break;
            case 'c': ct->oci_config = optarg; break;
            default: break;
        }
    }

    const char *env = getenv("CT_ROOTFS");
    if (env != NULL) ct->rootfs_path = (char *)env;

    return 0;
}

int rootful(int argc, char **argv) {
    int err = 1; // default to unsuccessful return
    cJSON *json = NULL;
    int oci_used = 0;

    cgroup_limits limits = {
        .memory_max = 2ULL << 30, // 2GB
        .memory_swap_max = 0,
    };

    char *envp[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "HOME=/root", "TERM=xterm-256color", NULL };
    ctconfig cfg = {
        .uid = 0,
        .gid = 0,
        .argv = argv,
        .envp = envp,
        .hostname = "ct1",
        .rootfs_path = "./alpine-rootfs",
        .cgroup_path = "/sys/fs/cgroup/ct",
        .limits     = limits,
    };

    if (cmd_parse(argc, argv, &cfg) != 0) {
        printf("Usage...\n");
        goto exit;
    }

    if (cfg.oci_config != NULL) {
        if (oci_parse(cfg.oci_config, &json) != 0) goto exit;
        if (oci_set(&cfg, json) != 0) goto exit;
        oci_used = 1;

        /* root.path is relative to the bundle dir = dirname(config_path) */
        static char rootfs_buf[PATH_MAX];
        if (cfg.rootfs_path[0] != '/') {
            const char *slash = strrchr(cfg.oci_config, '/');
            if (slash != NULL) {
                int dlen = (int)(slash - cfg.oci_config);
                snprintf(rootfs_buf, sizeof rootfs_buf, "%.*s/%s", dlen, cfg.oci_config, cfg.rootfs_path);
                cfg.rootfs_path = rootfs_buf;
            }
        }
    } else {
        cfg.argv = argv + optind; // don't break execve
        if (cfg.argv[0] == NULL) {
            fprintf(stderr, "ct: no command specified\n");
            goto exit;
        }
    }

    int ret = cgroup_init(&cfg);
    if (ret != 0) goto exit;

    char *base_child_buf = malloc(STACK_SIZE);
    if (!base_child_buf) goto exit;

    char *top_child_buf = base_child_buf + STACK_SIZE; // we need the top cause the stack grows downwards, malloc gives bottom
    int flags = CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWIPC | SIGCHLD;
    int pid = clone(container, top_child_buf, flags, &cfg);
    if (pid == -1) {
        perror("clone");
        goto cleanup;
    }

    /* cgroup setup */
    if (cgroup_set(&cfg, "cgroup.procs", (uint64_t)pid)) goto cleanup;
    if (cgroup_set(&cfg, "memory.max", cfg.limits.memory_max)) goto cleanup;
    if (cgroup_set(&cfg, "memory.swap.max", cfg.limits.memory_swap_max)) goto cleanup;

    int status;
    if (waitpid(pid, &status, 0) == -1) {
        perror("waitpid");
        goto cleanup;
    }
    else if (WIFSIGNALED(status)) {
        fprintf(stderr, "ct: killed by signal %d\n", WTERMSIG(status));
        goto cleanup;
    }
    else if (WIFEXITED(status)) {
        fprintf(stderr, "ct: exited with %d\n", WEXITSTATUS(status));
        goto cleanup;
    }

    if (rmdir(cfg.cgroup_path) == -1) {
        perror("rmdir cgroup");
        goto cleanup;
    }

    err = 0;
cleanup:
    if (oci_used) {
        free(cfg.argv);
        free(cfg.envp);
    }
    cJSON_Delete(json); // strings aliased by argv/envp go away with the tree
    free(base_child_buf);
exit:
    return err;
}

int main(int argc, char **argv) {
    return rootful(argc, argv);
}
