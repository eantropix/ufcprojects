#include "mcm_common.hpp"

#include <limits>
#include <omp.h>
#include <vector>

int main(int argc, char** argv) {
    McmConfig cfg = parse_args(argc, argv);
    if (cfg.threads > 0) {
        omp_set_num_threads(cfg.threads);
    }

    const int n = cfg.n;
    const int num_threads = omp_get_max_threads();
    const std::vector<uint64_t> r = build_dimensions(cfg);

    std::vector<uint64_t> C(static_cast<size_t>(n) * n, 0);
    std::vector<int32_t> S;
    if (cfg.print_parens) {
        S.assign(static_cast<size_t>(n) * n, 0);
    }

    constexpr int APEX_INNER_THRESHOLD = 256;

    double t0 = omp_get_wtime();

    for (int l = 1; l < n; ++l) {
        const int m = n - l;

        if (m >= num_threads || l < APEX_INNER_THRESHOLD || num_threads == 1) {
            // Regime A: paralelismo entre celulas da diagonal l (trabalho uniforme por celula)
            #pragma omp parallel for schedule(static)
            for (int i = 0; i < m; ++i) {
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

                C[static_cast<size_t>(i) * n + j] = best_cost;
                C[static_cast<size_t>(j) * n + i] = best_cost;
                if (cfg.print_parens) {
                    S[static_cast<size_t>(i) * n + j] = best_k;
                }
            }
        } else {
            // Regime B (apice da tabela): poucas celulas mas laco interno grande em k
            for (int i = 0; i < m; ++i) {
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

                C[static_cast<size_t>(i) * n + j] = global_best;
                C[static_cast<size_t>(j) * n + i] = global_best;
                if (cfg.print_parens) {
                    S[static_cast<size_t>(i) * n + j] = global_k;
                }
            }
        }
    }

    double t1 = omp_get_wtime();
    double total_s = t1 - t0;
    uint64_t optimal_cost = C[static_cast<size_t>(n) - 1];

    std::string parens;
    if (cfg.print_parens) {
        uint64_t checked = verify_tree_cost_rec(S, r, n, 0, n - 1);
        if (checked != optimal_cost) {
            std::cerr << "ERRO: custo reconstruido (" << checked
                      << ") difere do custo DP (" << optimal_cost << ")\n";
            return 2;
        }
        parens = reconstruct_parenthesization(S, n);
    }

    print_result("openmp", n, 1, num_threads, optimal_cost, total_s, total_s, 0.0, cfg.csv, parens);
    return 0;
}
