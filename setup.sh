#!/bin/bash

# Color codes for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m' # No Color

echo -e "${GREEN}╔════════════════════════════════════════╗${NC}"
echo -e "${GREEN}║  Tiny Container Engine Setup          ║${NC}"
echo -e "${GREEN}╚════════════════════════════════════════╝${NC}\n"

# Step 1: Build the Docker image
echo -e "${YELLOW}Step 1: Building Docker image...${NC}"
docker build -t tiny-container-lab .

if [ $? -ne 0 ]; then
    echo -e "${RED}✗ Failed to build Docker image${NC}"
    exit 1
fi

echo -e "${GREEN}✓ Docker image built successfully${NC}\n"

# Step 2: Run the container with necessary privileges
echo -e "${YELLOW}Step 2: Starting Docker container...${NC}"
echo -e "${CYAN}Note: This container needs --privileged flag to create namespaces${NC}\n"

docker run -it --rm \
    --privileged \
    --cgroupns=host \
    --name tiny-container-lab \
    -v "$(pwd)":/container-lab \
    -v /sys/fs/cgroup:/sys/fs/cgroup:rw \
    tiny-container-lab bash -c '
    clear
    echo -e "\033[0;32m╔════════════════════════════════════════════════════════════╗\033[0m"
    echo -e "\033[0;32m║     Container Engine Environment Ready                    ║\033[0m"
    echo -e "\033[0;32m╚════════════════════════════════════════════════════════════╝\033[0m"
    echo ""
    echo -e "\033[1;33m📋 Quick Start:\033[0m"
    echo ""
    echo -e "\033[0;36m1. Run interactive shell:\033[0m"
    echo "   ./container_engine /tmp/rootfs /bin/sh"
    echo ""
    echo -e "\033[0;36m2. Run test suite:\033[0m"
    echo "   ./test_containers.sh"
    echo ""
    echo -e "\033[1;33m🔍 Inside Container Commands:\033[0m"
    echo ""
    echo -e "\033[0;36m• Check cgroup limits:\033[0m"
    echo "   cat /sys/fs/cgroup/memory.max"
    echo "   cat /sys/fs/cgroup/cpu.max"
    echo "   cat /sys/fs/cgroup/pids.max"
    echo ""
    echo -e "\033[0;36m• Test network:\033[0m"
    echo "   ip addr show"
    echo "   ping -c 3 127.0.0.1"
    echo ""
    echo -e "\033[1;33m⚡ Stress Tests:\033[0m"
    echo ""
    echo -e "\033[0;36m• Memory limit (OOM expected):\033[0m"
    echo "   ./container_engine /tmp/rootfs /bin/sh -c \"dd if=/dev/zero of=/tmp/test bs=1M count=200\""
    echo ""
    echo -e "\033[0;36m• CPU limit:\033[0m"
    echo "   ./container_engine /tmp/rootfs /bin/sh -c \"while true; do :; done\" &"
    echo "   top to observe throttling"
    echo ""
    echo -e "\033[0;36m• PID limit:\033[0m"
    echo "   ./container_engine /tmp/rootfs /bin/sh -c \"for i in \\\$(seq 1 150); do sleep 100 & done\""
    echo ""
    echo -e "\033[1;33m🔄 Multiple Containers:\033[0m"
    echo ""
    echo "   In second terminal:"
    echo "   docker exec -it tiny-container-lab bash"
    echo ""
    echo -e "\033[0;32m════════════════════════════════════════════════════════════\033[0m"
    echo ""
    echo -e "\033[1;36mType ./test_containers.sh to start tests 🚀\033[0m"
    echo ""
    exec bash
'

echo -e "\n${GREEN}=== Setup Complete ===${NC}"
