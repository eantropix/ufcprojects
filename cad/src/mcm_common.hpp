#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

struct McmConfig {
    int n = 512;
    uint32_t seed = 42;
    int threads = 0;          // 0 = use OMP_NUM_THREADS / runtime default
    bool use_example = false; // Grama et al. Example 12.3
    bool print_parens = false;
    bool csv = false;
    std::vector<uint64_t> custom_dims;
};

inline void print_usage(const char* prog) {
    std::cerr << "Uso: " << prog << " [opcoes]\n"
              << "  --n <N>          Numero de matrizes (padrao: 512)\n"
              << "  --seed <S>       Semente deterministica para dimensoes (padrao: 42)\n"
              << "  --threads <T>    Sobrescreve numero de threads OpenMP\n"
              << "  --example        Executa o Exemplo 12.3 do livro (dims: 10,20,30,40)\n"
              << "  --dims <d0,...>  Lista de N+1 dimensoes separadas por virgula\n"
              << "  --print-parens   Imprime a parentetizacao otima reconstruida\n"
              << "  --csv            Saida em linha CSV para benchmarks\n";
}

inline McmConfig parse_args(int argc, char** argv) {
    McmConfig cfg;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--n" && i + 1 < argc) {
            cfg.n = std::atoi(argv[++i]);
        } else if (arg == "--seed" && i + 1 < argc) {
            cfg.seed = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--threads" && i + 1 < argc) {
            cfg.threads = std::atoi(argv[++i]);
        } else if (arg == "--example") {
            cfg.use_example = true;
        } else if (arg == "--dims" && i + 1 < argc) {
            std::string list = argv[++i];
            std::stringstream ss(list);
            std::string item;
            while (std::getline(ss, item, ',')) {
                if (!item.empty()) {
                    cfg.custom_dims.push_back(std::stoull(item));
                }
            }
        } else if (arg == "--print-parens") {
            cfg.print_parens = true;
        } else if (arg == "--csv") {
            cfg.csv = true;
        } else if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            std::exit(0);
        } else {
            std::cerr << "Argumento desconhecido: " << arg << "\n";
            print_usage(argv[0]);
            std::exit(1);
        }
    }

    if (cfg.use_example) {
        cfg.custom_dims = {10, 20, 30, 40};
        cfg.n = 3;
    } else if (!cfg.custom_dims.empty()) {
        if (cfg.custom_dims.size() < 2) {
            throw std::invalid_argument("--dims requer pelo menos 2 valores (1 matriz)");
        }
        cfg.n = static_cast<int>(cfg.custom_dims.size()) - 1;
    }

    if (cfg.n < 1) {
        throw std::invalid_argument("N deve ser >= 1");
    }
    return cfg;
}

inline std::vector<uint64_t> build_dimensions(const McmConfig& cfg) {
    if (!cfg.custom_dims.empty()) {
        return cfg.custom_dims;
    }
    std::mt19937 rng(cfg.seed);
    std::uniform_int_distribution<uint64_t> dist(10, 100);
    std::vector<uint64_t> dims(static_cast<size_t>(cfg.n) + 1);
    for (size_t i = 0; i < dims.size(); ++i) {
        dims[i] = dist(rng);
    }
    return dims;
}

inline void format_parens_rec(
    const std::vector<int32_t>& S,
    int n,
    int i,
    int j,
    std::ostringstream& out
) {
    if (i == j) {
        out << "A" << (i + 1);
        return;
    }
    int k = S[static_cast<size_t>(i) * n + j];
    out << "(";
    format_parens_rec(S, n, i, k, out);
    out << " x ";
    format_parens_rec(S, n, k + 1, j, out);
    out << ")";
}

inline std::string reconstruct_parenthesization(const std::vector<int32_t>& S, int n) {
    if (n <= 0) return "";
    std::ostringstream out;
    format_parens_rec(S, n, 0, n - 1, out);
    return out.str();
}

inline uint64_t verify_tree_cost_rec(
    const std::vector<int32_t>& S,
    const std::vector<uint64_t>& r,
    int n,
    int i,
    int j
) {
    if (i == j) return 0;
    int k = S[static_cast<size_t>(i) * n + j];
    if (k < i || k >= j) {
        throw std::runtime_error("Indice de corte S[i,j] invalido na reconstrucao");
    }
    uint64_t left = verify_tree_cost_rec(S, r, n, i, k);
    uint64_t right = verify_tree_cost_rec(S, r, n, k + 1, j);
    return left + right + r[i] * r[k + 1] * r[j + 1];
}

inline void print_result(
    const std::string& impl,
    int n,
    int mpi_ranks,
    int omp_threads,
    uint64_t optimal_cost,
    double total_s,
    double comp_s,
    double comm_s,
    bool csv,
    const std::string& parens = ""
) {
    int total_workers = mpi_ranks * omp_threads;
    if (csv) {
        std::cout << impl << ","
                  << n << ","
                  << mpi_ranks << ","
                  << omp_threads << ","
                  << total_workers << ","
                  << optimal_cost << ","
                  << std::fixed << std::setprecision(6)
                  << total_s << "," << comp_s << "," << comm_s << "\n";
        return;
    }

    std::cout << "[" << impl << "] "
              << "N=" << n
              << " | MPI=" << mpi_ranks
              << " | OMP=" << omp_threads
              << " | Workers=" << total_workers
              << " | Custo Otimo=" << optimal_cost
              << " | Tempo Total=" << std::fixed << std::setprecision(4) << total_s << " s"
              << " (Comp=" << comp_s << " s, Comm=" << comm_s << " s)\n";
    if (!parens.empty()) {
        std::cout << "Parentetizacao otima: " << parens << "\n";
    }
}
