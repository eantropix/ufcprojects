#include "mcm_common.hpp"

#include <chrono>
#include <limits>
#include <vector>

int main(int argc, char** argv) {
    McmConfig cfg = parse_args(argc, argv);
    const int n = cfg.n;
    const std::vector<uint64_t> r = build_dimensions(cfg);

    // Tabela de custos n x n (triangulo superior + espelho transposto no triangulo inferior)
    std::vector<uint64_t> C(static_cast<size_t>(n) * n, 0);
    std::vector<int32_t> S;
    if (cfg.print_parens) {
        S.assign(static_cast<size_t>(n) * n, 0);
    }

    auto t0 = std::chrono::steady_clock::now();

    for (int l = 1; l < n; ++l) {
        const int m = n - l;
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
    }

    auto t1 = std::chrono::steady_clock::now();
    double total_s = std::chrono::duration<double>(t1 - t0).count();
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

    print_result("serial", n, 1, 1, optimal_cost, total_s, total_s, 0.0, cfg.csv, parens);
    return 0;
}
