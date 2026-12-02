FROM debian:bookworm-slim

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ \
    make \
    openmpi-bin \
    libopenmpi-dev \
    openssh-server \
    openssh-client \
    python3 \
    python3-matplotlib \
    python3-pandas \
    python3-numpy \
    bc \
    procps \
    util-linux \
    && rm -rf /var/lib/apt/lists/*

# Create non-root user for MPI execution (UID/GID 1000 matches standard Linux host user)
ARG USER_UID=1000
ARG USER_GID=1000
RUN groupadd -g ${USER_GID} mpiuser \
    && useradd -m -u ${USER_UID} -g ${USER_GID} -s /bin/bash mpiuser \
    && usermod -p '*' mpiuser

# Configure OpenSSH server for cluster-internal key-based authentication
RUN mkdir -p /run/sshd \
    && sed -i 's/#PubkeyAuthentication yes/PubkeyAuthentication yes/' /etc/ssh/sshd_config \
    && sed -i 's/#PasswordAuthentication yes/PasswordAuthentication no/' /etc/ssh/sshd_config \
    && sed -i 's/UsePAM yes/UsePAM no/' /etc/ssh/sshd_config \
    && echo "AllowUsers mpiuser" >> /etc/ssh/sshd_config

# OpenMPI defaults tuned for Docker bridge networking and hybrid MPI+OpenMP
ENV OMPI_MCA_btl_tcp_if_exclude=lo,docker0 \
    OMPI_MCA_oob_tcp_if_exclude=lo,docker0 \
    OMPI_MCA_btl_vader_single_copy_mechanism=none \
    OMPI_MCA_hwloc_base_binding_policy=none

COPY docker-entrypoint.sh /usr/local/bin/docker-entrypoint.sh
RUN chmod +x /usr/local/bin/docker-entrypoint.sh

WORKDIR /workspace
EXPOSE 22

ENTRYPOINT ["/usr/local/bin/docker-entrypoint.sh"]
CMD ["/usr/sbin/sshd", "-D", "-e"]
