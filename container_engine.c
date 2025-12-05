#define _GNU_SOURCE
#include <sched.h>
#include <sys/sysmacros.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <sys/syscall.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <time.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <linux/sockios.h>
#include <arpa/inet.h>

// Configuration constants
#define STACK_SIZE (1024 * 1024)
#define CGROUP_BASE "/sys/fs/cgroup"
#define MEMORY_LIMIT "104857600" // 100MB in bytes
#define CPU_QUOTA "50000"        // 50% of one CPU (50ms out of 100ms period)
#define CPU_PERIOD "100000"      // 100ms period
#define PID_LIMIT "100"

struct container_config {
    int pipe_fd[2];
    char *rootfs_path;
    char **cmd_args;
    char *container_id;
    char *cgroup_path;
};

// Generate unique container ID
char* generate_container_id() {
    static char id[32];
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    snprintf(id, sizeof(id), "tc_%ld_%ld", ts.tv_sec, ts.tv_nsec);
    return id;
}

// Helper to write to files (used for cgroups)
int write_file(const char *path, const char *value) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd == -1) {
        return -1;
    }
    ssize_t bytes = write(fd, value, strlen(value));
    close(fd);
    if (bytes == -1) {
        return -1;
    }
    return 0;
}

// Read file content
int read_file(const char *path, char *buf, size_t size) {
    int fd = open(path, O_RDONLY);
    if (fd == -1) {
        return -1;
    }
    ssize_t bytes = read(fd, buf, size - 1);
    close(fd);
    if (bytes <= 0) {
        return -1;
    }
    buf[bytes] = '\0';
    // Remove trailing newline
    if (buf[bytes-1] == '\n') {
        buf[bytes-1] = '\0';
    }
    return 0;
}

// Enhanced Cgroup setup with proper v2 hierarchy
int setup_cgroups(pid_t child_pid, const char *container_id, char **cgroup_path_out) {
    char path[512];
    char pid_str[32];
    char buf[256];

    // Create parent and child cgroup directories
    char *parent_cgroup = malloc(512);
    char *child_cgroup = malloc(512);

    if (!parent_cgroup || !child_cgroup) {
        fprintf(stderr, "[Host] malloc failed for cgroup paths\n");
        free(parent_cgroup);
        free(child_cgroup);
        return -1;
    }

    snprintf(parent_cgroup, 512, "%s/tiny_container_parent_%s", CGROUP_BASE, container_id);
    snprintf(child_cgroup, 512, "%s/tiny_container_parent_%s/container", CGROUP_BASE, container_id);

    *cgroup_path_out = parent_cgroup;

    printf("[Host] Setting up cgroups for container %s (PID %d)\n", container_id, child_pid);

    // Step 1: Enable controllers at the root level if not already enabled
    snprintf(path, sizeof(path), "%s/cgroup.subtree_control", CGROUP_BASE);
    if (read_file(path, buf, sizeof(buf)) == 0) {
        printf("[Host] Root controllers: %s\n", buf);
    }

    // Try to enable controllers at root (may fail if already enabled, which is fine)
    write_file(path, "+memory +cpu +pids");

    // Step 2: Create the parent cgroup directory
    if (mkdir(parent_cgroup, 0755) == -1 && errno != EEXIST) {
        perror("[Host] mkdir parent cgroup failed");
        free(child_cgroup);
        free(parent_cgroup);
        return -1;
    }

    // Step 3: Enable controllers in the parent's subtree_control
    // This makes them available to children
    snprintf(path, sizeof(path), "%s/cgroup.subtree_control", parent_cgroup);
    if (write_file(path, "+memory +cpu +pids") == -1) {
        fprintf(stderr, "[Host] Failed to enable controllers in parent: %s\n", strerror(errno));
        rmdir(parent_cgroup);
        free(child_cgroup);
        free(parent_cgroup);
        return -1;
    }
    printf("[Host] Controllers enabled in parent cgroup\n");

    // Step 4: Create the child cgroup directory
    if (mkdir(child_cgroup, 0755) == -1 && errno != EEXIST) {
        perror("[Host] mkdir child cgroup failed");
        rmdir(parent_cgroup);
        free(child_cgroup);
        free(parent_cgroup);
        return -1;
    }

    // Step 5: Move process into the CHILD cgroup (not parent, due to "no internal process" rule)
    snprintf(pid_str, sizeof(pid_str), "%d", child_pid);
    snprintf(path, sizeof(path), "%s/cgroup.procs", child_cgroup);
    if (write_file(path, pid_str) == -1) {
        fprintf(stderr, "[Host] Failed to add process to child cgroup: %s\n", strerror(errno));
        rmdir(child_cgroup);
        rmdir(parent_cgroup);
        free(child_cgroup);
        free(parent_cgroup);
        return -1;
    }
    printf("[Host] Process moved to child cgroup\n");

    // Step 6: Set Memory Limit in the child cgroup
    snprintf(path, sizeof(path), "%s/memory.max", child_cgroup);
    if (write_file(path, MEMORY_LIMIT) == 0) {
        printf("[Host] Memory limit set to %s bytes (100 MB)\n", MEMORY_LIMIT);
    } else {
        fprintf(stderr, "[Host] Warning: Failed to set memory limit: %s\n", strerror(errno));
    }

    // Disable Swap
    snprintf(path, sizeof(path), "%s/memory.swap.max", child_cgroup);
    write_file(path, "0");

    // Step 7: Set CPU Quota in the child cgroup
    snprintf(path, sizeof(path), "%s/cpu.max", child_cgroup);
    char cpu_max[64];
    snprintf(cpu_max, sizeof(cpu_max), "%s %s", CPU_QUOTA, CPU_PERIOD);
    if (write_file(path, cpu_max) == 0) {
        printf("[Host] CPU quota set to 50%% of one core\n");
    } else {
        fprintf(stderr, "[Host] Warning: Failed to set CPU limit: %s\n", strerror(errno));
    }

    // Step 8: Set PID limit in the child cgroup
    snprintf(path, sizeof(path), "%s/pids.max", child_cgroup);
    if (write_file(path, PID_LIMIT) == 0) {
        printf("[Host] PID limit set to %s processes\n", PID_LIMIT);
    } else {
        fprintf(stderr, "[Host] Warning: Failed to set PID limit: %s\n", strerror(errno));
    }

    // Verify the limits were set
    snprintf(path, sizeof(path), "%s/memory.max", child_cgroup);
    if (read_file(path, buf, sizeof(buf)) == 0) {
        printf("[Host] Verified memory.max: %s\n", buf);
    }

    snprintf(path, sizeof(path), "%s/cpu.max", child_cgroup);
    if (read_file(path, buf, sizeof(buf)) == 0) {
        printf("[Host] Verified cpu.max: %s\n", buf);
    }

    snprintf(path, sizeof(path), "%s/pids.max", child_cgroup);
    if (read_file(path, buf, sizeof(buf)) == 0) {
        printf("[Host] Verified pids.max: %s\n", buf);
    }

    // Store child cgroup path for bind mount
    free(*cgroup_path_out);
    *cgroup_path_out = child_cgroup;

    return 0;
}

void cleanup_cgroups(const char *cgroup_path) {
    if (!cgroup_path) return;

    char parent_path[512];
    char *last_slash = strrchr(cgroup_path, '/');
    if (last_slash) {
        strncpy(parent_path, cgroup_path, last_slash - cgroup_path);
        parent_path[last_slash - cgroup_path] = '\0';
    }

    // Kill any remaining processes in child
    char path[512];
    snprintf(path, sizeof(path), "%s/cgroup.kill", cgroup_path);
    write_file(path, "1");

    usleep(100000); // Wait 100ms for cleanup

    // Remove child, then parent
    rmdir(cgroup_path);
    if (last_slash) {
        rmdir(parent_path);
    }
}

// Set resource limits using rlimit
int set_resource_limits() {
    struct rlimit limit;

    limit.rlim_cur = limit.rlim_max = 10 * 1024 * 1024;
    if (setrlimit(RLIMIT_FSIZE, &limit) == -1) {
        perror("[Container] setrlimit FSIZE");
    }

    limit.rlim_cur = limit.rlim_max = 1024;
    if (setrlimit(RLIMIT_NOFILE, &limit) == -1) {
        perror("[Container] setrlimit NOFILE");
    }

    limit.rlim_cur = limit.rlim_max = 0;
    if (setrlimit(RLIMIT_CORE, &limit) == -1) {
        perror("[Container] setrlimit CORE");
    }

    return 0;
}

// Setup network namespace with loopback
int setup_network() {
    struct ifreq ifr;
    int sockfd;

    // Create socket for ioctl operations
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("[Container] socket creation failed");
        return -1;
    }

    // Bring up loopback interface
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, "lo", IFNAMSIZ);

    // Get current flags
    if (ioctl(sockfd, SIOCGIFFLAGS, &ifr) < 0) {
        perror("[Container] SIOCGIFFLAGS failed");
        close(sockfd);
        return -1;
    }

    // Set interface up
    ifr.ifr_flags |= IFF_UP | IFF_RUNNING;
    if (ioctl(sockfd, SIOCSIFFLAGS, &ifr) < 0) {
        perror("[Container] SIOCSIFFLAGS failed");
        close(sockfd);
        return -1;
    }

    close(sockfd);
    printf("[Container] Loopback interface configured\n");
    return 0;
}

// Pivot Root Logic
int do_pivot_root(const char *new_root) {
    if (mount(new_root, new_root, NULL, MS_BIND | MS_REC, NULL) == -1) {
        perror("[Container] bind mount new_root failed");
        return -1;
    }

    char put_old[256];
    snprintf(put_old, sizeof(put_old), "%s/.pivot_root_old", new_root);
    mkdir(put_old, 0700);

    if (syscall(SYS_pivot_root, new_root, put_old) == -1) {
        perror("[Container] pivot_root failed");
        umount2(put_old, MNT_DETACH);
        rmdir(put_old);
        return -1;
    }

    if (chdir("/") == -1) {
        perror("[Container] chdir / failed");
        return -1;
    }

    if (umount2("/.pivot_root_old", MNT_DETACH) == -1) {
        perror("[Container] umount old root failed");
    }
    rmdir("/.pivot_root_old");

    return 0;
}

// Setup /dev with essential device nodes
int setup_dev() {
    if (mount("tmpfs", "/dev", "tmpfs", MS_NOSUID | MS_STRICTATIME, "mode=755") == -1) {
        perror("[Container] mount /dev failed");
        return -1;
    }

    mknod("/dev/null", S_IFCHR | 0666, makedev(1, 3));
    mknod("/dev/zero", S_IFCHR | 0666, makedev(1, 5));
    mknod("/dev/full", S_IFCHR | 0666, makedev(1, 7));
    mknod("/dev/random", S_IFCHR | 0666, makedev(1, 8));
    mknod("/dev/urandom", S_IFCHR | 0666, makedev(1, 9));
    mknod("/dev/tty", S_IFCHR | 0666, makedev(5, 0));

    mkdir("/dev/pts", 0755);
    if (mount("devpts", "/dev/pts", "devpts", 0, "newinstance,ptmxmode=0666") == -1) {
        perror("[Container] mount /dev/pts failed");
    }

    symlink("/dev/pts/ptmx", "/dev/ptmx");
    symlink("/proc/self/fd", "/dev/fd");
    symlink("/proc/self/fd/0", "/dev/stdin");
    symlink("/proc/self/fd/1", "/dev/stdout");
    symlink("/proc/self/fd/2", "/dev/stderr");

    return 0;
}

// Drop capabilities
int drop_capabilities() {
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == -1) {
        perror("[Container] prctl NO_NEW_PRIVS");
        return -1;
    }

    if (prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) == -1) {
        perror("[Container] prctl SET_DUMPABLE");
    }

    return 0;
}

int child_process(void *arg) {
    struct container_config *config = (struct container_config *)arg;
    char ch;

    // Wait for parent signal (after cgroup setup)
    close(config->pipe_fd[1]);
    if (read(config->pipe_fd[0], &ch, 1) != 1) {
        fprintf(stderr, "[Container] Failed to read from pipe\n");
    }
    close(config->pipe_fd[0]);

    printf("[Container] Child process started (PID: %d, Container ID: %s)\n",
           getpid(), config->container_id);

    // 1. Set hostname
    char hostname[64];
    snprintf(hostname, sizeof(hostname), "container-%s", config->container_id);
    if (sethostname(hostname, strlen(hostname)) == -1) {
        perror("[Container] sethostname");
    }

    // 2. Make root mount private BEFORE pivot_root
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) == -1) {
        perror("[Container] mount / private");
    }

    // 3. Change root filesystem
    if (do_pivot_root(config->rootfs_path) != 0) {
        fprintf(stderr, "[Container] pivot_root failed, trying chroot\n");
        if (chroot(config->rootfs_path) != 0) {
            perror("[Container] chroot");
            return -1;
        }
        if (chdir("/") != 0) {
            perror("[Container] chdir");
            return -1;
        }
    }

    // 4. Mount /proc
    mkdir("/proc", 0555);
    if (mount("proc", "/proc", "proc", MS_NODEV | MS_NOSUID | MS_NOEXEC, NULL) == -1) {
        perror("[Container] mount /proc failed");
    }

    // 5. Setup /dev
    mkdir("/dev", 0755);
    setup_dev();

    // 6. Mount /sys
    mkdir("/sys", 0555);
    if (mount("sysfs", "/sys", "sysfs", MS_NODEV | MS_NOSUID | MS_NOEXEC, NULL) == -1) {
        perror("[Container] mount /sys failed");
    }

    // 7. Mount cgroup2 properly and bind only the child cgroup (FIXED)
    // Create mount point
    if (mkdir("/sys/fs", 0755) == -1 && errno != EEXIST) {
        perror("[Container] mkdir /sys/fs");
    }
    if (mkdir("/sys/fs/cgroup", 0755) == -1 && errno != EEXIST) {
        perror("[Container] mkdir /sys/fs/cgroup");
    }

    // Attempt to mount cgroup2 (a fresh v2 view inside the container)
    if (mount("cgroup2", "/sys/fs/cgroup", "cgroup2",
              MS_NOSUID | MS_NOEXEC | MS_NODEV, NULL) == -1) {
        // If mount fails, print a warning but continue (host may not allow)
        fprintf(stderr, "[Container] Warning: mount cgroup2 failed: %s\n", strerror(errno));
    }

    // Build where we want the container-specific view to appear
    char container_cgroup_view[512];
    snprintf(container_cgroup_view, sizeof(container_cgroup_view),
             "/sys/fs/cgroup/tiny_container_parent_%s/container", config->container_id);

    // Ensure the path exists in the container
    if (mkdir(container_cgroup_view, 0755) == -1 && errno != EEXIST) {
        // If creation fails, warn and continue; we still attempt bind
        fprintf(stderr, "[Container] Warning: mkdir %s failed: %s\n", container_cgroup_view, strerror(errno));
    }

    // Bind mount ONLY the specific child cgroup from the host into this location
    // if (config->cgroup_path) {
    //     if (mount(config->cgroup_path, container_cgroup_view, NULL, MS_BIND, NULL) == -1) {
    //         fprintf(stderr, "[Container] Failed to bind container cgroup: %s\n", strerror(errno));
    //     } else {
    //         printf("[Container] Cgroup limits accessible at: %s\n", container_cgroup_view);
    //     }
    // } else {
    //     fprintf(stderr, "[Container] No host cgroup path provided to bind\n");
    // }
        if (config->cgroup_path) {
        // Debug info: print the host path string we were given
        fprintf(stderr, "[DEBUG] Attempting bind: host_path='%s' -> container_view='%s'\n",
                config->cgroup_path, container_cgroup_view);

        // Does the source path exist (from child's namespace perspective)?
        if (access(config->cgroup_path, F_OK) == 0) {
            fprintf(stderr, "[DEBUG] Host cgroup path exists (access OK)\n");
        } else {
            fprintf(stderr, "[DEBUG] Host cgroup path does NOT exist (access failed errno=%d: %s)\n",
                    errno, strerror(errno));
        }

        // Attempt bind and capture errno on failure
        if (mount(config->cgroup_path, container_cgroup_view, NULL, MS_BIND, NULL) == -1) {
            int e = errno;
            fprintf(stderr, "[Container] Failed to bind container cgroup: errno=%d (%s)\n", e, strerror(e));
            // show current mounts for diagnosis
            system("echo '[DEBUG] current mounts:'; mount | grep cgroup || true");
            system("echo '[DEBUG] ls -l /sys/fs/cgroup:'; ls -l /sys/fs/cgroup || true");
            system("echo '[DEBUG] ls -l container_view parent:'; ls -l $(dirname \"container_cgroup_view\") 2>/dev/null || true");
        } else {
            printf("[Container] Cgroup limits accessible at: %s\n", container_cgroup_view);
            // show the files we expect
            system("echo '[DEBUG] files in bound cgroup:'; ls -l /sys/fs/cgroup/tiny_container_parent_*/* 2>/dev/null || true");
        }
    } else {
        fprintf(stderr, "[Container] No host cgroup path provided to bind\n");
    }


    // 8. Setup /tmp
    mkdir("/tmp", 0777);
    if (mount("tmpfs", "/tmp", "tmpfs", MS_NODEV | MS_NOSUID, "size=10m") == -1) {
        perror("[Container] mount /tmp failed");
    }

    // 9. Setup network (loopback)
    setup_network();

    // 10. Set resource limits
    set_resource_limits();

    // 11. Drop capabilities
    drop_capabilities();

    // 12. Set environment variables
    clearenv();
    setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/usr/local/sbin:/usr/sbin:/sbin", 1);
    setenv("HOME", "/root", 1);
    setenv("TERM", "xterm", 1);
    setenv("HOSTNAME", hostname, 1);
    setenv("CONTAINER_ID", config->container_id, 1);

    // Set environment variable with cgroup path for easier access
    char cgroup_path_env[512];
    snprintf(cgroup_path_env, sizeof(cgroup_path_env),
             "/sys/fs/cgroup/tiny_container_parent_%s/container", config->container_id);
    setenv("CGROUP_PATH", cgroup_path_env, 1);

    printf("[Container] Container initialization complete. Executing command...\n");
    printf("[Container] Cgroup limits accessible at: %s\n\n", cgroup_path_env);

    // 13. Execute the command
    execvp(config->cmd_args[0], config->cmd_args);

    perror("[Container] execvp failed");
    return -1;
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <rootfs_path> <command> [args...]\n", argv[0]);
        fprintf(stderr, "Example: %s /tmp/rootfs /bin/sh\n", argv[0]);
        return 1;
    }

    struct container_config config;
    config.rootfs_path = argv[1];
    config.cmd_args = &argv[2];
    config.container_id = generate_container_id();
    config.cgroup_path = NULL;

    // Create pipe for synchronization
    if (pipe(config.pipe_fd) == -1) {
        perror("[Host] pipe");
        return 1;
    }

    // Allocate stack for child process
    char *stack = malloc(STACK_SIZE);
    if (!stack) {
        perror("[Host] malloc");
        return 1;
    }

    printf("[Host] Starting container %s\n", config.container_id);
    printf("[Host] Rootfs: %s\n", config.rootfs_path);
    printf("[Host] Command: %s\n", config.cmd_args[0]);

    // Clone flags for namespace isolation
    int flags = CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWNS |
                CLONE_NEWNET | CLONE_NEWIPC | SIGCHLD;

    // Create child process with namespaces
    pid_t child_pid = clone(child_process, stack + STACK_SIZE, flags, &config);

    if (child_pid == -1) {
        perror("[Host] clone");
        free(stack);
        return 1;
    }

    printf("[Host] Container started with PID: %d\n", child_pid);

    // Setup cgroups for resource limiting
    if (setup_cgroups(child_pid, config.container_id, &config.cgroup_path) != 0) {
        fprintf(stderr, "[Host] Warning: Cgroup setup failed\n");
    }

    // Signal child to proceed
    close(config.pipe_fd[0]);
    write(config.pipe_fd[1], "x", 1);
    close(config.pipe_fd[1]);

    // Wait for child to complete
    int status;
    waitpid(child_pid, &status, 0);

    if (WIFEXITED(status)) {
        printf("\n[Host] Container %s exited with status: %d\n",
               config.container_id, WEXITSTATUS(status));
    } else if (WIFSIGNALED(status)) {
        printf("\n[Host] Container %s killed by signal: %d (%s)\n",
               config.container_id, WTERMSIG(status),
               WTERMSIG(status) == 9 ? "SIGKILL - likely OOM" : "");
    }

    // Cleanup
    cleanup_cgroups(config.cgroup_path);
    free(config.cgroup_path);
    free(stack);

    return 0;
}
