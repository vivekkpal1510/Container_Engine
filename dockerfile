FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y \
    gcc make wget curl file \
    iproute2 iputils-ping net-tools procps \
    ca-certificates && \
    apt-get clean && rm -rf /var/lib/apt/lists/*
WORKDIR /container-lab
COPY container_engine.c .
COPY test_containers.sh .
RUN chmod +x test_containers.sh
RUN gcc -o container_engine container_engine.c
RUN mkdir -p /tmp/rootfs && cd /tmp/rootfs && \
    wget -q https://dl-cdn.alpinelinux.org/alpine/v3.19/releases/x86_64/alpine-minirootfs-3.19.0-x86_64.tar.gz && \
    tar -xzf alpine-minirootfs-3.19.0-x86_64.tar.gz && \
    rm alpine-minirootfs-3.19.0-x86_64.tar.gz
RUN chmod +x /tmp/rootfs/bin/busybox && \
    ln -sf /bin/busybox /tmp/rootfs/bin/sh
CMD ["/bin/bash"]
