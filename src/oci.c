#include <cjson/cJSON.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "types.h"

int oci_load_config(const char *config_path, char *buf, size_t size);
int oci_parse(const char *config_path, cJSON **cfg);
int oci_set(ctconfig *st_arg, cJSON *cfg);

static char **oci_to_strarray(cJSON *arr, const char *name) {
    int n = cJSON_GetArraySize(arr);
    char **out = malloc(((size_t)n + 1) * sizeof(char *));
    if (!out) {
        fprintf(stderr, "ct: out of memory\n");
        return NULL;
    }
    for (int i = 0; i < n; i++) {
        cJSON *item = cJSON_GetArrayItem(arr, i);
        if (!cJSON_IsString(item)) {
            fprintf(stderr, "ct: %s[%d] must be a string\n", name, i);
            free(out);
            return NULL;
        }
        out[i] = item->valuestring;
    }
    out[n] = NULL; // execve needs a NULL-terminated array
    return out;
}

/* Copy a numeric field into *out if present, leaving *out untouched otherwise.
 * Missing cgroup resources are valid (the limit simply isn't set). */
static void oci_u64(cJSON *obj, const char *key, uint64_t *out) {
    if (obj == NULL) return;
    cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsNumber(item)) *out = (uint64_t)item->valuedouble;
}

int oci_load_config(const char *config_path, char *buf, size_t size) {
    int fd = open(config_path, O_RDONLY);
    if (fd < 0) {
        perror("load_config: open");
        return 1;
    }
    ssize_t n = read(fd, buf, size - 1); // leave room for the NUL
    if (n < 0) {
        perror("load_config: read");
        close(fd);
        return 1;
    }
    buf[n] = '\0'; // cJSON_Parse needs a NUL-terminated string

    close(fd);
    return 0;
}

int oci_parse(const char *config_path, cJSON **cfg) {
    char buf[2048];
    if (oci_load_config(config_path, buf, sizeof buf) != 0) {
        return 1;
    }
    *cfg = cJSON_Parse(buf);
    if (!*cfg) {
        fprintf(stderr, "ct: bad config.json\n");
        return 1;
    }
    return 0;
}

int oci_set(ctconfig *st_arg, cJSON *cfg) {
    cJSON *root = cJSON_GetObjectItemCaseSensitive(cfg, "root");
    cJSON *root_path = root ? cJSON_GetObjectItemCaseSensitive(root, "path") : NULL; // relative path
    cJSON *host = cJSON_GetObjectItemCaseSensitive(cfg, "hostname");
    cJSON *process = cJSON_GetObjectItemCaseSensitive(cfg, "process");
    cJSON *process_args = process ? cJSON_GetObjectItemCaseSensitive(process, "args") : NULL;
    cJSON *process_env = process ? cJSON_GetObjectItemCaseSensitive(process, "env") : NULL;
    cJSON *process_user = process ? cJSON_GetObjectItemCaseSensitive(process, "user") : NULL;
    cJSON *process_cwd = process ? cJSON_GetObjectItemCaseSensitive(process, "cwd") : NULL;

    /* cgroup v2 limits, from OCI linux.resources */
    cJSON *linux = cJSON_GetObjectItemCaseSensitive(cfg, "linux");
    cJSON *resources = linux ? cJSON_GetObjectItemCaseSensitive(linux, "resources") : NULL;
    cJSON *mem_res = resources ? cJSON_GetObjectItemCaseSensitive(resources, "memory") : NULL;
    cJSON *cpu_res = resources ? cJSON_GetObjectItemCaseSensitive(resources, "cpu") : NULL;
    cJSON *pids_res = resources ? cJSON_GetObjectItemCaseSensitive(resources, "pids") : NULL;

    /* values applied in container() in main.c */
    if (cJSON_IsString(root_path)) {
        st_arg->rootfs_path = root_path->valuestring;
    } else {
        fprintf(stderr, "ct: root.path must be a string\n");
        return 1;
    }
    if (cJSON_IsString(host)) {
        st_arg->hostname = host->valuestring;
    } else {
        fprintf(stderr, "ct: hostname must be a string\n");
        return 1;
    }
    if (cJSON_IsObject(process_user)) {
        cJSON *uid = cJSON_GetObjectItemCaseSensitive(process_user, "uid");
        cJSON *gid = cJSON_GetObjectItemCaseSensitive(process_user, "gid");
        if (!cJSON_IsNumber(uid) || !cJSON_IsNumber(gid)) {
            fprintf(stderr, "ct: process.user.uid/gid must be numbers\n");
            return 1;
        }
        st_arg->uid = uid->valueint;
        st_arg->gid = gid->valueint;
    } else {
        fprintf(stderr, "ct: process.user must be an object\n");
        return 1;
    }

    if (cJSON_IsArray(process_args)) {
        st_arg->argv = oci_to_strarray(process_args, "process.args");
        if (!st_arg->argv) return 1;
    } else {
        fprintf(stderr, "ct: process.args must be an array\n");
        return 1;
    }
    if (cJSON_IsArray(process_env)) {
        st_arg->envp = oci_to_strarray(process_env, "process.env");
        if (!st_arg->envp) return 1;
    } else {
        fprintf(stderr, "ct: process.env must be an array\n");
        return 1;
    }
    if (cJSON_IsString(process_cwd)) {
        st_arg->cwd = process_cwd->valuestring;
    } else {
        fprintf(stderr, "ct: process.cwd must be a string\n");
        return 1;
    }

    /* OCI linux.resources -> cgroup v2 controller:
        memory.limit -> memory.max
        memory.swap  -> memory.swap.max
        cpu.quota    -> cpu.max   (quota, period)
        pids.limit   -> pids.max
    */
    oci_u64(mem_res, "limit", &st_arg->limits.memory_max);
    oci_u64(mem_res, "swap", &st_arg->limits.memory_swap_max);
    oci_u64(cpu_res, "quota", &st_arg->limits.cpu_max);
    oci_u64(pids_res, "limit", &st_arg->limits.pids_max);

    return 0;
}
