#!/usr/bin/env bash
set -euo pipefail

HOSTFILE="/workspace/hostfile"
PASS=0
FAIL=0

assert_eq() {
    local label="$1"
    local expected="$2"
    local actual="$3"
    if [ "$expected" = "$actual" ]; then
        echo "[OK] $label => $actual"
        PASS=$((PASS + 1))
    else
        echo "[FALHA] $label => esperado '$expected', obtido '$actual'" >&2
        FAIL=$((FAIL + 1))
    fi
}

echo "================================================================="
echo " Suíte de Verificação — Parentetização Ótima de Matrizes (12.5.1)"
echo "================================================================="

# 1. Exemplo 12.3 do livro (Grama et al.): dims = [10, 20, 30, 40] -> custo 18000, ((A1 x A2) x A3)
echo ""
echo ">>> Teste 1: Exemplo 12.3 do livro-texto"
for cfg in \
    "serial|./bin/mcm_serial --example --print-parens" \
    "omp_4|OMP_NUM_THREADS=4 ./bin/mcm_omp --example --print-parens --threads 4" \
    "mpi_4x1|OMP_NUM_THREADS=1 mpirun --hostfile $HOSTFILE -np 4 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --example --print-parens --threads 1" \
    "hybrid_2x2|OMP_NUM_THREADS=2 mpirun --hostfile $HOSTFILE -np 2 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --example --print-parens --threads 2"; do
    name="${cfg%%|*}"
    cmd="${cfg#*|}"
    out="$(eval "$cmd")"
    cost="$(echo "$out" | sed -n 's/.*Custo Otimo=\([0-9]*\).*/\1/p')"
    parens="$(echo "$out" | sed -n 's/^Parentetizacao otima: //p')"
    assert_eq "Exemplo 12.3 ($name) custo" "18000" "$cost"
    assert_eq "Exemplo 12.3 ($name) parentetizacao" "((A1 x A2) x A3)" "$parens"
done

# 2. Instâncias aleatórias determinísticas (inclui N não divisível e N > 256 para testar Regime B do OpenMP)
echo ""
echo ">>> Teste 2: Igualdade exata de custo e reconstrução em múltiplos tamanhos N"
for N in 8 33 128 300; do
    ref_line="$(./bin/mcm_serial --n "$N" --seed 42 --csv)"
    ref_cost="$(echo "$ref_line" | cut -d',' -f6)"
    echo "Referência serial (N=$N): custo=$ref_cost"

    for cfg in \
        "omp_4|OMP_NUM_THREADS=4 ./bin/mcm_omp --n $N --seed 42 --threads 4 --csv" \
        "mpi_2x1|OMP_NUM_THREADS=1 mpirun --hostfile $HOSTFILE -np 2 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --n $N --seed 42 --threads 1 --csv" \
        "mpi_4x1|OMP_NUM_THREADS=1 mpirun --hostfile $HOSTFILE -np 4 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --n $N --seed 42 --threads 1 --csv" \
        "hybrid_2x2|OMP_NUM_THREADS=2 mpirun --hostfile $HOSTFILE -np 2 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --n $N --seed 42 --threads 2 --csv" \
        "hybrid_4x2|OMP_NUM_THREADS=2 mpirun --hostfile $HOSTFILE -np 4 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --n $N --seed 42 --threads 2 --csv"; do
        name="${cfg%%|*}"
        cmd="${cfg#*|}"
        line="$(eval "$cmd")"
        cost="$(echo "$line" | cut -d',' -f6)"
        assert_eq "N=$N ($name)" "$ref_cost" "$cost"
    done

    # Verifica reconstrução da árvore de parentetização no híbrido (exit code 0 garante verify_tree_cost_rec == optimal_cost)
    OMP_NUM_THREADS=2 mpirun --hostfile "$HOSTFILE" -np 2 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS \
        ./bin/mcm_hybrid --n "$N" --seed 42 --threads 2 --print-parens >/dev/null
    assert_eq "N=$N (hybrid_2x2 reconstrucao valida)" "0" "$?"
done

echo ""
echo "================================================================="
echo " Resultado: $PASS passou(aram), $FAIL falhou(aram)"
echo "================================================================="
[ "$FAIL" -eq 0 ]
