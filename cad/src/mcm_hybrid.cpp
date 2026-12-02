#include "mcm_common.hpp"

#include <algorithm>
#include <limits>
#include <mpi.h>
#include <omp.h>
#include <vector>

int main(int argc, char** argv) {
    int provided = 0;
    MPI_Init_thread(&argc, &argv, MPI_THREAD_FUNNELED, &provided);

    int rank = 0;
    int size = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    if (provided < MPI_THREAD_FUNNELED && rank == 0) {
        std::cerr << "Aviso: MPI nao forneceu MPI_THREAD_FUNNELED (fornecido=" << provided << ")\n";
    }

    McmConfig cfg = parse_args(argc, argv);
    if (cfg.threads > 0) {
        omp_set_num_threads(cfg.threads);
    }

    const int n = cfg.n;
    const int num_threads = omp_get_max_threads();

    // Rank 0 gera as dimensoes e transmite a todos os processos via MPI_Bcast
    std::vector<uint64_t> r(static_cast<size_t>(n) + 1);
    if (rank == 0) {
        r = build_dimensions(cfg);
    }
    MPI_Bcast(r.data(), n + 1, MPI_UINT64_T, 0, MPI_COMM_WORLD);

    // Tabela de custos n x n (triangulo superior + espelho transposto no triangulo inferior)
    std::vector<uint64_t> C(static_cast<size_t>(n) * n, 0);
    std::vector<int32_t> S;
    if (cfg.print_parens) {
        S.assign(static_cast<size_t>(n) * n, 0);
    }

    // Buffers reutilizaveis para evitar alocacoes por diagonal
    std::vector<int> counts(size, 0);
    std::vector<int> displs(size, 0);
    std::vector<uint64_t> local_costs(static_cast<size_t>(n), 0);
    std::vector<uint64_t> diag_costs(static_cast<size_t>(n), 0);
    std::vector<int32_t> local_splits;
    std::vector<int32_t> diag_splits;
    if (cfg.print_parens) {
        local_splits.assign(static_cast<size_t>(n), 0);
        diag_splits.assign(static_cast<size_t>(n), 0);
    }

    constexpr int APEX_INNER_THRESHOLD = 256;

    MPI_Barrier(MPI_COMM_WORLD);
    double t_start = MPI_Wtime();
    double t_comp = 0.0;
    double t_comm = 0.0;

    // Varredura por diagonais l = 1 .. n - 1 (Grama et al., Secao 12.5.1)
    for (int l = 1; l < n; ++l) {
        const int m = n - l; // Numero de subproblemas ativos na diagonal l

        // Nivel 1 (MPI): particionamento balanceado por blocos contiguos da diagonal ativa
        const int base = m / size;
        const int rem = m % size;
        int offset = 0;
        for (int p = 0; p < size; ++p) {
            counts[p] = base + (p < rem ? 1 : 0);
            displs[p] = offset;
            offset += counts[p];
        }

        const int local_m = counts[rank];
        const int i_start = displs[rank];

        double c0 = MPI_Wtime();

        // Nivel 2 (OpenMP): paralelismo adaptativo em dois regimes dentro de cada rank MPI
        if (local_m > 0) {
            if (local_m >= num_threads || l < APEX_INNER_THRESHOLD || num_threads == 1) {
                // Regime A: paralelismo entre celulas da diagonal atribuida ao rank
                #pragma omp parallel for schedule(static)
                for (int idx = 0; idx < local_m; ++idx) {
                    const int i = i_start + idx;
                    const int j = i + l;
                    const uint64_t ri = r[i];
                    const uint64_t rj1 = r[j + 1];
                    const uint64_t* __restrict__ row_i = C.data() + static_cast<size_t>(i) * n;
                    const uint64_t* __restrict__ col_j = C.data() + static_cast<size_t>(j) * n;

                    uint64_t best_cost = std::numeric_limits<uint64_t>::max();
                    int32_t best_k = i;

                    for (int k = i; k < j; ++k) {
                        const uint64_t cost = row_i[k] + col_j[k + 1] + ri * r[k + 1] * rj1;
                        if (cost < best_cost) {
                            best_cost = cost;
                            best_k = k;
                        }
                    }

                    local_costs[idx] = best_cost;
                    if (cfg.print_parens) {
                        local_splits[idx] = best_k;
                    }
                }
            } else {
                // Regime B (apice): paralelismo intra-celula na reducao sobre k (Secao 12.6)
                for (int idx = 0; idx < local_m; ++idx) {
                    const int i = i_start + idx;
                    const int j = i + l;
                    const uint64_t ri = r[i];
                    const uint64_t rj1 = r[j + 1];
                    const uint64_t* __restrict__ row_i = C.data() + static_cast<size_t>(i) * n;
                    const uint64_t* __restrict__ col_j = C.data() + static_cast<size_t>(j) * n;

                    uint64_t global_best = std::numeric_limits<uint64_t>::max();
                    int32_t global_k = i;

                    #pragma omp parallel
                    {
                        uint64_t local_best = std::numeric_limits<uint64_t>::max();
                        int32_t local_k = i;

                        #pragma omp for schedule(static) nowait
                        for (int k = i; k < j; ++k) {
                            const uint64_t cost = row_i[k] + col_j[k + 1] + ri * r[k + 1] * rj1;
                            if (cost < local_best) {
                                local_best = cost;
                                local_k = k;
                            }
                        }

                        #pragma omp critical
                        {
                            if (local_best < global_best ||
                                (local_best == global_best && local_k < global_k)) {
                                global_best = local_best;
                                global_k = local_k;
                            }
                        }
                    }

                    local_costs[idx] = global_best;
                    if (cfg.print_parens) {
                        local_splits[idx] = global_k;
                    }
                }
            }
        }

        double c1 = MPI_Wtime();
        t_comp += (c1 - c0);

        // Comunicacao coletiva all-to-all broadcast da diagonal l (Secao 12.5.1)
        if (size > 1) {
            double m0 = MPI_Wtime();
            MPI_Allgatherv(
                local_costs.data(),
                local_m,
                MPI_UINT64_T,
                diag_costs.data(),
                counts.data(),
                displs.data(),
                MPI_UINT64_T,
                MPI_COMM_WORLD
            );
            if (cfg.print_parens) {
                MPI_Allgatherv(
                    local_splits.data(),
                    local_m,
                    MPI_INT32_T,
                    diag_splits.data(),
                    counts.data(),
                    displs.data(),
                    MPI_INT32_T,
                    MPI_COMM_WORLD
                );
            }
            double m1 = MPI_Wtime();
            t_comm += (m1 - m0);
        }

        // Atualiza a tabela local C (triangulo superior + espelho transposto)
        const uint64_t* src_costs = (size > 1) ? diag_costs.data() : local_costs.data();
        const int32_t* src_splits = (size > 1) ? diag_splits.data() : local_splits.data();

        double u0 = MPI_Wtime();
        for (int i = 0; i < m; ++i) {
            const int j = i + l;
            const uint64_t val = src_costs[i];
            C[static_cast<size_t>(i) * n + j] = val;
            C[static_cast<size_t>(j) * n + i] = val;
            if (cfg.print_parens) {
                S[static_cast<size_t>(i) * n + j] = src_splits[i];
            }
        }
        double u1 = MPI_Wtime();
        t_comp += (u1 - u0);
    }

    double t_end = MPI_Wtime();
    double local_total = t_end - t_start;

    double max_total = 0.0, max_comp = 0.0, max_comm = 0.0;
    MPI_Reduce(&local_total, &max_total, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_comp, &max_comp, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    MPI_Reduce(&t_comm, &max_comm, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);

    int exit_code = 0;
    if (rank == 0) {
        uint64_t optimal_cost = C[static_cast<size_t>(n) - 1];
        std::string parens;
        if (cfg.print_parens) {
            uint64_t checked = verify_tree_cost_rec(S, r, n, 0, n - 1);
            if (checked != optimal_cost) {
                std::cerr << "ERRO: custo reconstruido (" << checked
                          << ") difere do custo DP (" << optimal_cost << ")\n";
                exit_code = 2;
            } else {
                parens = reconstruct_parenthesization(S, n);
            }
        }
        if (exit_code == 0) {
            std::string label = (size == 1) ? "hybrid_1mpi"
                                            : (num_threads == 1 ? "mpi" : "hybrid");
            print_result(label, n, size, num_threads, optimal_cost,
                         max_total, max_comp, max_comm, cfg.csv, parens);
        }
    }

    MPI_Finalize();
    return exit_code;
}
