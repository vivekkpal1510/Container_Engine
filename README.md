# Tiny Container Engine

A minimal container runtime implementation in C that demonstrates core containerization concepts including namespaces, cgroups, and filesystem isolation.

## Features

### 1. **Namespace Isolation**
- **PID Namespace**: Process isolation - container processes can't see host processes
- **UTS Namespace**: Hostname isolation - container has its own hostname
- **Mount Namespace**: Filesystem isolation - separate mount points
- **Network Namespace**: Network isolation - isolated network stack
- **IPC Namespace**: Inter-process communication isolation

### 2. **Resource Limiting (via cgroups v2)**
- **Memory Limit**: 100MB RAM limit with swap disabled (OOM kill on excess)
- **CPU Limit**: 50% of one CPU core
- **PID Limit**: Maximum 100 processes (prevents fork bombs)
- **File Size Limit**: 10MB per file using rlimit

### 3. **Filesystem Isolation**
- **pivot_root**: Changes root filesystem to isolate container
- **tmpfs mounts**: Isolated /dev, /tmp with size limits
- **proc/sys mounting**: Container-specific process and system info

### 4. **Security Features**
- **Capability dropping**: Prevents privilege escalation
- **No new privileges**: Blocks setuid binaries from gaining privileges
- **Device node control**: Only essential devices created in /dev
- **Resource limits**: Prevents resource exhaustion attacks

## Project Structure

```
.
├── container_engine.c    # Main container runtime implementation
├── Dockerfile           # Docker container to run the engine
├── setup.sh            # Automated setup script
└── README.md           # This file
```

## Prerequisites

- Docker Desktop for Mac (installed and running)
- Basic understanding of containers and Linux

## Quick Start

### Option 1: Using the setup script (Recommended)

```bash
# Make the setup script executable
chmod +x setup.sh

# Run the setup script
./setup.sh
```

This will:
1. Build the Docker image with Ubuntu and necessary tools
2. Create an Alpine Linux rootfs for your containers
3. Compile the container engine
4. Start an interactive session

### Option 2: Manual setup

```bash
# Build the Docker image
docker build -t tiny-container-lab .

# Run the Docker container
docker run -it --rm --privileged \
    --name tiny-container-lab \
    -v "$(pwd)":/container-lab \
    tiny-container-lab bash

# Inside the Docker container, you can now run the container engine
./container_engine /tmp/rootfs /bin/sh
```

## Usage Examples

### 1. Run an interactive shell
```bash
./container_engine /tmp/rootfs /bin/sh
```

### 2. Run the init script
```bash
./container_engine /tmp/rootfs /init.sh
```

### 3. Test memory limit (will be OOM killed)
```bash
./container_engine /tmp/rootfs /bin/sh -c "cat /dev/zero | head -c 200M > /tmp/test"
```

### 4. Test CPU limit (monitor with top in another terminal)
```bash
./container_engine /tmp/rootfs /bin/sh -c "while true; do :; done"
```

### 5. Check container limits from inside
```bash
./container_engine /tmp/rootfs /bin/sh -c "cat /sys/fs/cgroup/memory.max"
```

### 6. List processes (only container processes visible)
```bash
./container_engine /tmp/rootfs /bin/sh -c "ps aux"
```

## Understanding the Implementation

### How Namespaces Work
The container engine uses `clone()` with namespace flags to create isolated environments:
- Each namespace type provides a different layer of isolation
- Processes inside can't see or affect the host system

### How Resource Limits Work
Using cgroups v2:
1. Create a cgroup directory: `/sys/fs/cgroup/tiny_container`
2. Move the container process into this cgroup
3. Set limits by writing to cgroup files:
   - `memory.max` - RAM limit
   - `cpu.max` - CPU quota
   - `pids.max` - Process limit

### How Filesystem Isolation Works
1. **pivot_root**: Changes the root directory to the new rootfs
2. The old root is unmounted and removed
3. Container can only see files in the new rootfs

## Troubleshooting

### "Operation not permitted" errors
- Ensure Docker container runs with `--privileged` flag
- This is required for creating namespaces and mounting filesystems

### Cgroup warnings
- If you see cgroup warnings, the limits may not work
- Check if cgroup v2 is enabled: `mount | grep cgroup2`
- Inside Docker, cgroup controllers must be delegated

### Memory limit not working
- Ensure the cgroup memory controller is enabled
- Check: `cat /sys/fs/cgroup/cgroup.controllers`
- Should include "memory"

## Architecture Diagram

```
┌─────────────────────────────────────────┐
│         Mac OS (Host)                   │
│  ┌───────────────────────────────────┐  │
│  │     Docker Container (Ubuntu)     │  │
│  │  ┌─────────────────────────────┐  │  │
│  │  │  Tiny Container Engine      │  │  │
│  │  │  ┌───────────────────────┐  │  │  │
│  │  │  │   User Container      │  │  │  │
│  │  │  │   (Alpine Linux)      │  │  │  │
│  │  │  │   - PID namespace     │  │  │  │
│  │  │  │   - Network namespace │  │  │  │
│  │  │  │   - Mount namespace   │  │  │  │
│  │  │  │   - UTS namespace     │  │  │  │
│  │  │  │   - IPC namespace     │  │  │  │
│  │  │  │   - Cgroup limits     │  │  │  │
│  │  │  └───────────────────────┘  │  │  │
│  │  └─────────────────────────────┘  │  │
│  └───────────────────────────────────┘  │
└─────────────────────────────────────────┘
```

## Learning Resources

- [Linux Namespaces Man Page](https://man7.org/linux/man-pages/man7/namespaces.7.html)
- [Cgroups v2 Documentation](https://www.kernel.org/doc/html/latest/admin-guide/cgroup-v2.html)
- [Container Internals](https://www.redhat.com/en/blog/container-internals-series)

## Next Steps

To extend this project, you could add:
1. Network configuration (veth pairs, bridges)
2. Volume mounting support
3. Image management (layers, overlayfs)
4. Container lifecycle management (pause, resume, kill)
5. Seccomp filters for syscall filtering
6. AppArmor/SELinux profiles

## License

This is an educational project for learning container internals.