#!/usr/bin/env bash
set -euo pipefail

HOSTFILE="/workspace/hostfile"
OUT_DIR="/workspace/results"
mkdir -p "$OUT_DIR"

STRONG_CSV="$OUT_DIR/strong_scaling.csv"
WEAK_CSV="$OUT_DIR/weak_scaling.csv"
HEADER="impl,n,mpi_ranks,omp_threads,total_workers,cost,total_s,comp_s,comm_s"

REPEATS="${REPEATS:-3}"
REPEATS_LARGE="${REPEATS_LARGE:-1}"

echo "$HEADER" > "$STRONG_CSV"
echo "$HEADER" > "$WEAK_CSV"

run_serial() {
    local n="$1" out="$2" reps="$3"
    for ((r = 1; r <= reps; r++)); do
        ./bin/mcm_serial --n "$n" --seed 42 --csv | tee -a "$out"
    done
}

run_omp() {
    local n="$1" t="$2" out="$3" reps="$4"
    for ((r = 1; r <= reps; r++)); do
        OMP_NUM_THREADS="$t" ./bin/mcm_omp --n "$n" --seed 42 --threads "$t" --csv | tee -a "$out"
    done
}

run_hybrid() {
    local n="$1" p="$2" t="$3" out="$4" reps="$5"
    for ((r = 1; r <= reps; r++)); do
        OMP_NUM_THREADS="$t" mpirun --hostfile "$HOSTFILE" -np "$p" --map-by ppr:1:node --bind-to none \
            -x OMP_NUM_THREADS ./bin/mcm_hybrid --n "$n" --seed 42 --threads "$t" --csv | tee -a "$out"
    done
}

echo "================================================================="
echo " Benchmark 1: Escalabilidade Forte (1024, 2048, 4096, 8192)"
echo "================================================================="
for N in 1024 2048 4096 8192; do
    reps="$REPEATS"
    if [ "$N" -ge 8192 ]; then
        reps="$REPEATS_LARGE"
    fi
    echo ">>> N = $N (repetições = $reps)"
    run_serial "$N" "$STRONG_CSV" "$reps"
    run_omp    "$N" 2 "$STRONG_CSV" "$reps"
    run_omp    "$N" 4 "$STRONG_CSV" "$reps"
    run_omp    "$N" 8 "$STRONG_CSV" "$reps"
    run_hybrid "$N" 2 1 "$STRONG_CSV" "$reps"
    run_hybrid "$N" 4 1 "$STRONG_CSV" "$reps"
    run_hybrid "$N" 2 2 "$STRONG_CSV" "$reps"
    run_hybrid "$N" 2 4 "$STRONG_CSV" "$reps"
    run_hybrid "$N" 4 2 "$STRONG_CSV" "$reps"
done

echo ""
echo "================================================================="
echo " Benchmark 2: Escalabilidade Fraca (N^3 / p ≈ constante, base N0=1536)"
echo "================================================================="
# p=1 -> N=1536, p=2 -> N=1935, p=4 -> N=2438, p=8 -> N=3072
run_serial 1536 "$WEAK_CSV" "$REPEATS"
run_omp    1935 2 "$WEAK_CSV" "$REPEATS"
run_hybrid 1935 2 1 "$WEAK_CSV" "$REPEATS"
run_omp    2438 4 "$WEAK_CSV" "$REPEATS"
run_hybrid 2438 4 1 "$WEAK_CSV" "$REPEATS"
run_hybrid 2438 2 2 "$WEAK_CSV" "$REPEATS"
run_omp    3072 8 "$WEAK_CSV" "$REPEATS"
run_hybrid 3072 2 4 "$WEAK_CSV" "$REPEATS"
run_hybrid 3072 4 2 "$WEAK_CSV" "$REPEATS"

echo ""
echo "Benchmarks concluídos! Dados salvos em:"
echo "  - $STRONG_CSV"
echo "  - $WEAK_CSV"
