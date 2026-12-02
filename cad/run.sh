#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

# Detect usable docker compose command (supports freshly-added docker group via newgrp)
USE_NEWGRP=0
if docker info >/dev/null 2>&1; then
    USE_NEWGRP=0
elif command -v newgrp >/dev/null 2>&1 && newgrp docker <<< "docker info" >/dev/null 2>&1; then
    USE_NEWGRP=1
else
    echo "Erro: Docker não está acessível. Inicie o daemon (sudo systemctl start docker) ou adicione seu usuário ao grupo docker." >&2
    exit 1
fi

run_dc() {
    if [ "$USE_NEWGRP" = "1" ]; then
        local cmd="docker compose"
        local arg
        for arg in "$@"; do
            cmd+=" $(printf '%q' "$arg")"
        done
        newgrp docker <<< "$cmd"
    else
        docker compose "$@"
    fi
}

exec_master() {
    run_dc exec -T -u mpiuser master bash -lc "$1"
}

cmd="${1:-help}"
shift || true

case "$cmd" in
    up)
        echo "[1/2] Construindo imagem e iniciando cluster MPI de 4 nós (master + worker1..3)..."
        run_dc up -d --build
        echo "[2/2] Verificando conectividade MPI entre os 4 contêineres..."
        exec_master "mpirun --hostfile /workspace/hostfile -np 4 --map-by ppr:1:node hostname"
        echo "Cluster pronto!"
        ;;
    build)
        echo "Compilando mcm_serial, mcm_omp e mcm_hybrid dentro do cluster..."
        exec_master "cd /workspace && make clean && make"
        ;;
    test)
        exec_master "cd /workspace && bash scripts/verify.sh"
        ;;
    demo)
        N="${1:-1024}"
        echo "================================================================="
        echo " DEMO AO VIVO — Parentetização Ótima de Matrizes (Cap. 12.5.1)"
        echo "================================================================="
        echo ""
        echo ">>> 1) Exemplo 12.3 do livro (Grama et al., dims: 10x20, 20x30, 30x40)"
        exec_master "cd /workspace && OMP_NUM_THREADS=2 mpirun --hostfile /workspace/hostfile -np 2 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --example --print-parens --threads 2"
        echo ""
        echo ">>> 2) Verificando distribuição de processos MPI nos 4 nós Docker:"
        exec_master "mpirun --hostfile /workspace/hostfile -np 4 --map-by ppr:1:node --bind-to none bash -c 'echo \"Rank \$OMPI_COMM_WORLD_RANK executando em \$(hostname)\"'"
        echo ""
        echo ">>> 3) Comparativo de desempenho (N = $N matrizes):"
        echo "--- Sequencial (1 núcleo) ---"
        exec_master "cd /workspace && ./bin/mcm_serial --n $N"
        echo "--- OpenMP (1 nó x 4 threads) ---"
        exec_master "cd /workspace && OMP_NUM_THREADS=4 ./bin/mcm_omp --n $N --threads 4"
        echo "--- MPI Puro (4 nós Docker x 1 thread) ---"
        exec_master "cd /workspace && OMP_NUM_THREADS=1 mpirun --hostfile /workspace/hostfile -np 4 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --n $N --threads 1"
        echo "--- Híbrido MPI + OpenMP (2 nós Docker x 2 threads = 4 workers) ---"
        exec_master "cd /workspace && OMP_NUM_THREADS=2 mpirun --hostfile /workspace/hostfile -np 2 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --n $N --threads 2"
        echo "--- Híbrido MPI + OpenMP (4 nós Docker x 2 threads = 8 workers) ---"
        exec_master "cd /workspace && OMP_NUM_THREADS=2 mpirun --hostfile /workspace/hostfile -np 4 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --n $N --threads 2"
        ;;
    bench)
        exec_master "cd /workspace && bash scripts/benchmark.sh && python3 scripts/plot_results.py"
        ;;
    plot)
        exec_master "cd /workspace && python3 scripts/plot_results.py"
        ;;
    shell)
        if [ "$USE_NEWGRP" = "1" ]; then
            echo "Dica: abra um novo login ou execute 'newgrp docker' para sessão interativa."
            newgrp docker <<< "docker compose exec -u mpiuser master bash"
        else
            docker compose exec -u mpiuser master bash
        fi
        ;;
    down)
        run_dc down -v
        ;;
    help|*)
        cat <<'EOF'
Uso: ./run.sh <comando>

Comandos:
  up          Constrói a imagem Docker e sobe o cluster MPI de 4 nós
  build       Compila mcm_serial, mcm_omp e mcm_hybrid no contêiner master
  test        Executa a suíte automatizada de testes de corretude
  demo [N]    Executa demonstração ao vivo (Exemplo 12.3 + comparativo em N matrizes, padrão N=1024)
  bench       Executa os benchmarks de escalabilidade forte/fraca e gera os gráficos em results/
  plot        Regera apenas os gráficos a partir de results/*.csv
  shell       Abre um shell interativo no nó master como mpiuser
  down        Encerra e remove os contêineres e o volume SSH temporário
EOF
        ;;
esac
