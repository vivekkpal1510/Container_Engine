#!/bin/bash

# Color codes
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

echo -e "${GREEN}=== Multi-Container Test Suite ===${NC}\n"

# Compile the container engine
echo -e "${YELLOW}Compiling container engine...${NC}"
gcc -o container_engine container_engine.c
if [ $? -ne 0 ]; then
    echo -e "${RED}Compilation failed${NC}"
    exit 1
fi
echo -e "${GREEN}✓ Compiled successfully${NC}\n"

# Detect cgroup values safely
print_cgroup_value() {
    local file="$1"
    local label="$2"

    if [ -f "$file" ]; then
        echo "  $label: $(cat "$file")"
        return
    fi

    # fallback: search any matching tiny_container_parent/*/container
    local alt=$(find /sys/fs/cgroup -maxdepth 3 -type f -name "$(basename "$file")" 2>/dev/null | head -n 1)

    if [ -n "$alt" ]; then
        echo "  $label: $(cat "$alt")  (via fallback)"
    else
        echo "  $label: not accessible"
    fi
}

# -------------------------------
# Test 1: Single Container
# -------------------------------
test_single_container() {
    echo -e "${BLUE}=== Test 1: Single Container ===${NC}"
    echo -e "Running basic shell in container...\n"

    ./container_engine /tmp/rootfs /bin/sh -c '
        echo "Container Info:"
        echo "  Hostname: $(hostname)"
        echo "  PID: $$"
        echo "  Container ID: $CONTAINER_ID"
        echo "  Cgroup Path: $CGROUP_PATH"
        echo ""

        echo "Network Status:"
        ip addr show lo 2>/dev/null || echo "(ip not available)"
        echo ""

        echo "Cgroup Limits:"
        print_cgroup_value() {
            if [ -f "$1" ]; then
                echo "  $2: $(cat $1)"
            else
                echo "  $2: not accessible"
            fi
        }

        print_cgroup_value "$CGROUP_PATH/memory.max" "Memory Max"
        print_cgroup_value "$CGROUP_PATH/cpu.max" "CPU Max"
        print_cgroup_value "$CGROUP_PATH/pids.max" "PID Max"
        echo ""

        echo "Process Count:"
        ps aux 2>/dev/null | wc -l || echo "ps not available"
    '
    echo ""
}

# -------------------------------
# Test 2: Multiple Containers
# -------------------------------
test_multiple_containers() {
    echo -e "${BLUE}=== Test 2: Multiple Containers (Parallel) ===${NC}"
    echo -e "Starting 3 containers simultaneously...\n"

    # Container 1
    (
        echo -e "${GREEN}[Container 1] Starting...${NC}"
        ./container_engine /tmp/rootfs /bin/sh -c '
            echo "[C1] ID: $CONTAINER_ID"
            [ -f "$CGROUP_PATH/memory.max" ] && echo "[C1] Memory Limit: $(cat $CGROUP_PATH/memory.max)"
            sleep 2
            echo "[C1] Finished"
        '
    ) &

    # Container 2
    (
        echo -e "${GREEN}[Container 2] Starting...${NC}"
        ./container_engine /tmp/rootfs /bin/sh -c '
            echo "[C2] ID: $CONTAINER_ID"
            [ -f "$CGROUP_PATH/cpu.max" ] && echo "[C2] CPU Limit: $(cat $CGROUP_PATH/cpu.max)"
            sleep 2
            echo "[C2] Finished"
        '
    ) &

    # Container 3
    (
        echo -e "${GREEN}[Container 3] Starting...${NC}"
        ./container_engine /tmp/rootfs /bin/sh -c '
            echo "[C3] ID: $CONTAINER_ID"
            [ -f "$CGROUP_PATH/pids.max" ] && echo "[C3] PID Limit: $(cat $CGROUP_PATH/pids.max)"
            sleep 2
            echo "[C3] Finished"
        '
    ) &

    wait
    echo -e "\n${GREEN}All containers completed${NC}\n"
}

# -------------------------------
# Test 3: Memory Limit (OOM)
# -------------------------------
test_memory_limit() {
    echo -e "${BLUE}=== Test 3: Memory Limit (OOM Kill) ===${NC}"
    echo -e "Trying to allocate 200MB (limit is 100MB)...\n"

    ./container_engine /tmp/rootfs /bin/sh -c '
        echo "Container ID: $CONTAINER_ID"

        if [ -f "$CGROUP_PATH/memory.max" ]; then
            echo "Memory limit: $(cat $CGROUP_PATH/memory.max)"
        else
            echo "Memory limit: unknown"
        fi

        echo "Attempting to allocate 200MB..."
        dd if=/dev/zero of=/tmp/big bs=1M count=200
        echo "ERROR: If you see this, OOM did NOT happen!"
    '

    code=$?
    if [ $code -eq 137 ] || [ $code -eq 9 ]; then
        echo -e "${GREEN}✓ OOM Kill Worked${NC}"
    else
        echo -e "${YELLOW}⚠ Process exited with $code (OOM expected)${NC}"
    fi
    echo ""
}

# -------------------------------
# Test 4: CPU Limit
# -------------------------------
test_cpu_limit() {
    echo -e "${BLUE}=== Test 4: CPU Limit ===${NC}"
    echo -e "Running CPU-intensive loop (expected ~50%)...\n"

    timeout 5 ./container_engine /tmp/rootfs /bin/sh -c '
        echo "Container ID: $CONTAINER_ID"
        echo "CPU Limit: $(cat $CGROUP_PATH/cpu.max)"
        while true; do :; done
    ' &

    PID=$!
    sleep 1

    echo "Monitoring CPU usage..."
    for i in 1 2 3; do
        sleep 1
        top -b -n1 -p $PID | grep "$PID" || true
    done

    wait $PID
    echo ""
}

# -------------------------------
# Test 5: PID Limit
# -------------------------------
test_pid_limit() {
    echo -e "${BLUE}=== Test 5: PID Limit ===${NC}"
    echo -e "Trying to create more than 100 processes...\n"

    ./container_engine /tmp/rootfs /bin/sh -c '
        echo "Container ID: $CONTAINER_ID"
        echo "PID Limit: $(cat $CGROUP_PATH/pids.max)"
        echo "Spawning 150 processes..."

        count=0
        for i in $(seq 1 150); do
            if sleep 100 &>/dev/null & then
                count=$((count+1))
            fi
        done

        echo "Processes created: $count"
        if [ $count -lt 150 ]; then
            echo "✓ PID limit enforced"
        else
            echo "✗ PID limit failed"
        fi

        killall sleep 2>/dev/null
    '
    echo ""
}

# -------------------------------
# Test 6: Network Isolation
# -------------------------------
test_network() {
    echo -e "${BLUE}=== Test 6: Network Isolation ===${NC}\n"

    ./container_engine /tmp/rootfs /bin/sh -c '
        echo "Container ID: $CONTAINER_ID"
        echo "Network Interfaces:"
        ip link show || echo "(ip not found)"

        echo "Testing loopback:"
        ping -c 2 127.0.0.1 || echo "(ping not found)"
    '
    echo ""
}

# -------------------------------
# Main Menu
# -------------------------------
echo "Select test to run:"
echo "  1) Single container"
echo "  2) Multiple containers"
echo "  3) Memory limit test"
echo "  4) CPU limit test"
echo "  5) PID limit test"
echo "  6) Network isolation test"
echo "  7) Run all tests"
echo "  8) Interactive container shell"
echo ""

read -p "Enter choice (1-8): " choice

case $choice in
    1) test_single_container ;;
    2) test_multiple_containers ;;
    3) test_memory_limit ;;
    4) test_cpu_limit ;;
    5) test_pid_limit ;;
    6) test_network ;;
    7)
        test_single_container
        test_multiple_containers
        test_memory_limit
        test_cpu_limit
        test_pid_limit
        test_network
        ;;
    8)
        echo -e "${GREEN}Starting interactive shell...${NC}"
        ./container_engine /tmp/rootfs /bin/sh
        ;;
    *)
        echo -e "${RED}Invalid choice${NC}"
        ;;
esac

echo -e "${GREEN}=== Tests Complete ===${NC}"
