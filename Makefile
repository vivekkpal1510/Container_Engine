.PHONY: all build run clean test help

# Compiler settings
CC = gcc
CFLAGS = -Wall -Wextra -O2
TARGET = container_engine
SOURCE = container_engine.c

# Docker settings
IMAGE_NAME = tiny-container-lab
CONTAINER_NAME = tiny-container-lab

# Colors for output
GREEN = \033[0;32m
YELLOW = \033[1;33m
RED = \033[0;31m
NC = \033[0m # No Color

all: build

# Compile the container engine locally
build:
	@echo "$(GREEN)Compiling container engine...$(NC)"
	$(CC) $(CFLAGS) -o $(TARGET) $(SOURCE)
	@echo "$(GREEN)✓ Build successful$(NC)"

# Build Docker image
docker-build:
	@echo "$(YELLOW)Building Docker image...$(NC)"
	docker build -t $(IMAGE_NAME) .
	@echo "$(GREEN)✓ Docker image built$(NC)"

# Run Docker container
docker-run: docker-build
	@echo "$(YELLOW)Starting container environment...$(NC)"
	docker run -it --rm \
		--privileged \
		--name $(CONTAINER_NAME) \
		-v "$$(pwd)":/container-lab \
		$(IMAGE_NAME)

# Run container engine with test rootfs
run: build
	@echo "$(GREEN)Starting container...$(NC)"
	./$(TARGET) /tmp/rootfs /bin/sh

# Run tests
test: build
	@echo "$(GREEN)Running tests...$(NC)"
	./test_containers.sh

# Run a single test container
test-single: build
	@echo "$(GREEN)Testing single container...$(NC)"
	./$(TARGET) /tmp/rootfs /bin/sh -c 'echo "Container ID: $$CONTAINER_ID"; \
		cat /sys/fs/cgroup/memory.max; \
		ip addr show lo'

# Run multiple containers (background)
test-multi: build
	@echo "$(GREEN)Starting 3 containers...$(NC)"
	./$(TARGET) /tmp/rootfs /bin/sh -c 'sleep 5' &
	./$(TARGET) /tmp/rootfs /bin/sh -c 'sleep 5' &
	./$(TARGET) /tmp/rootfs /bin/sh -c 'sleep 5' &
	@echo "$(GREEN)Waiting for containers...$(NC)"
	@wait
	@echo "$(GREEN)All containers finished$(NC)"

# Test memory limit
test-memory: build
	@echo "$(YELLOW)Testing memory limit (will trigger OOM)...$(NC)"
	./$(TARGET) /tmp/rootfs /bin/sh -c \
		'dd if=/dev/zero of=/tmp/test bs=1M count=200' || true

# Test CPU limit
test-cpu: build
	@echo "$(YELLOW)Testing CPU limit (run for 5 seconds)...$(NC)"
	timeout 5 ./$(TARGET) /tmp/rootfs /bin/sh -c 'while true; do :; done' || true

# Test network
test-network: build
	@echo "$(GREEN)Testing network...$(NC)"
	./$(TARGET) /tmp/rootfs /bin/sh -c \
		'ip addr show; ping -c 3 127.0.0.1'

# Clean up compiled files
clean:
	@echo "$(YELLOW)Cleaning up...$(NC)"
	rm -f $(TARGET)
	@echo "$(GREEN)✓ Cleaned$(NC)"

# Clean Docker resources
docker-clean:
	@echo "$(YELLOW)Cleaning Docker resources...$(NC)"
	docker rmi $(IMAGE_NAME) 2>/dev/null || true
	docker rm -f $(CONTAINER_NAME) 2>/dev/null || true
	@echo "$(GREEN)✓ Docker resources cleaned$(NC)"

# Full clean
distclean: clean docker-clean
	@echo "$(GREEN)✓ Full cleanup complete$(NC)"

# Help command
help:
	@echo "$(GREEN)Tiny Container Engine - Makefile Commands$(NC)"
	@echo ""
	@echo "$(YELLOW)Building:$(NC)"
	@echo "  make build          - Compile container engine locally"
	@echo "  make docker-build   - Build Docker image"
	@echo "  make docker-run     - Build and run Docker environment"
	@echo ""
	@echo "$(YELLOW)Running:$(NC)"
	@echo "  make run            - Run single container"
	@echo "  make test           - Run full test suite"
	@echo "  make test-single    - Quick single container test"
	@echo "  make test-multi     - Test multiple containers"
	@echo ""
	@echo "$(YELLOW)Specific Tests:$(NC)"
	@echo "  make test-memory    - Test memory limit (OOM)"
	@echo "  make test-cpu       - Test CPU limit"
	@echo "  make test-network   - Test network isolation"
	@echo ""
	@echo "$(YELLOW)Cleanup:$(NC)"
	@echo "  make clean          - Remove compiled files"
	@echo "  make docker-clean   - Remove Docker resources"
	@echo "  make distclean      - Full cleanup"
	@echo ""
	@echo "$(YELLOW)Other:$(NC)"
	@echo "  make help           - Show this help message"