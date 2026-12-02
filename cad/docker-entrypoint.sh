#!/usr/bin/env bash
set -euo pipefail

SSH_DIR="/home/mpiuser/.ssh"
mkdir -p "$SSH_DIR"

# Atomically generate an ephemeral cluster-internal SSH keypair on the shared volume
(
    flock -x 200
    if [ ! -f "$SSH_DIR/id_ed25519" ]; then
        ssh-keygen -t ed25519 -N "" -f "$SSH_DIR/id_ed25519" -C "mpiuser@cad-cluster" >/dev/null
        cp "$SSH_DIR/id_ed25519.pub" "$SSH_DIR/authorized_keys"
        cat <<'EOF' > "$SSH_DIR/config"
Host *
    StrictHostKeyChecking no
    UserKnownHostsFile /dev/null
    LogLevel ERROR
EOF
    fi
    chown -R mpiuser:mpiuser "$SSH_DIR"
    chmod 700 "$SSH_DIR"
    chmod 600 "$SSH_DIR/id_ed25519" "$SSH_DIR/authorized_keys" "$SSH_DIR/config"
    chmod 644 "$SSH_DIR/id_ed25519.pub"
) 200>"$SSH_DIR/.keygen.lock"

exec "$@"
