#!/usr/bin/env python3
"""Gera gráficos em PT-BR a partir dos CSVs de escalabilidade forte e fraca."""

from pathlib import Path
import pandas as pd
import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

RESULTS_DIR = Path("/workspace/results")
if not RESULTS_DIR.exists():
    RESULTS_DIR = Path(__file__).resolve().parent.parent / "results"

STRONG_CSV = RESULTS_DIR / "strong_scaling.csv"
WEAK_CSV = RESULTS_DIR / "weak_scaling.csv"

plt.rcParams.update({
    "figure.dpi": 160,
    "axes.grid": True,
    "grid.alpha": 0.3,
    "font.size": 10,
    "axes.titlesize": 12,
    "axes.labelsize": 10,
    "legend.fontsize": 9,
})


def config_label(row) -> str:
    impl = row["impl"]
    p = int(row["mpi_ranks"])
    t = int(row["omp_threads"])
    if impl == "serial":
        return "Sequencial (1×1)"
    if impl == "openmp":
        return f"OpenMP (1×{t})"
    if impl == "mpi":
        return f"MPI ({p}×1)"
    return f"Híbrido ({p}×{t})"


def aggregate(df: pd.DataFrame) -> pd.DataFrame:
    agg = (
        df.groupby(["impl", "n", "mpi_ranks", "omp_threads", "total_workers"], as_index=False)
        .agg(
            total_s=("total_s", "median"),
            total_std=("total_s", "std"),
            comp_s=("comp_s", "median"),
            comm_s=("comm_s", "median"),
        )
    )
    agg["total_std"] = agg["total_std"].fillna(0.0)
    return agg


def plot_strong_scaling(df: pd.DataFrame) -> None:
    agg = aggregate(df)
    serial_times = agg[agg["impl"] == "serial"].set_index("n")["total_s"].to_dict()
    agg["speedup"] = agg.apply(lambda r: serial_times[r["n"]] / r["total_s"], axis=1)
    agg["eficiencia"] = agg["speedup"] / agg["total_workers"]

    sizes = sorted(agg["n"].unique())
    max_n = max(sizes)

    # 1. Speedup vs Workers (grade 2x2 se 4 tamanhos, senão linha única)
    if len(sizes) == 4:
        fig, axes_grid = plt.subplots(2, 2, figsize=(11.2, 8.6), sharey=True)
        axes = axes_grid.flatten()
    else:
        fig, axes = plt.subplots(1, len(sizes), figsize=(5.2 * len(sizes), 4.6), sharey=True)
        if len(sizes) == 1:
            axes = [axes]

    styles = {
        "openmp": ("OpenMP puro (1 nó)", "o-", "#1f77b4"),
        "mpi": ("MPI puro (N nós × 1 thread)", "s--", "#d62728"),
        "hybrid": ("Híbrido MPI + OpenMP", "D-", "#2ca02c"),
    }

    for idx_ax, (ax, n) in enumerate(zip(axes, sizes)):
        sub = agg[agg["n"] == n]
        workers_all = sorted(sub["total_workers"].unique())
        ax.plot(workers_all, workers_all, "k:", linewidth=1.4, label="Speedup Ideal (linear)")

        t_s = serial_times[n]
        for impl, (label, fmt, color) in styles.items():
            part = sub[sub["impl"] == impl].sort_values("total_workers")
            if part.empty:
                continue
            best = part.groupby("total_workers", as_index=False)["speedup"].max()
            xs = [1] + best["total_workers"].tolist()
            ys = [1.0] + best["speedup"].tolist()
            ax.plot(xs, ys, fmt, color=color, linewidth=2.0, markersize=6, label=label)

        ax.set_title(f"N = {n} matrizes ($T_S$ = {t_s:.2f} s)")
        ax.set_xlabel("Número Total de Workers (P × T)")
        ax.set_xticks(workers_all)
        if (len(sizes) == 4 and idx_ax % 2 == 0) or (len(sizes) != 4 and idx_ax == 0):
            ax.set_ylabel("Speedup ($S = T_S / T_P$)")
        ax.legend(loc="upper left")

    fig.suptitle("Escalabilidade Forte — Parentetização Ótima de Matrizes (Cap. 12.5.1)", y=1.01)
    fig.tight_layout()
    fig.savefig(RESULTS_DIR / "escalabilidade_forte_speedup.png", bbox_inches="tight")
    plt.close(fig)

    # 2. Eficiência Paralela vs Workers
    if len(sizes) == 4:
        fig, axes_grid = plt.subplots(2, 2, figsize=(11.2, 8.6), sharey=True)
        axes = axes_grid.flatten()
    else:
        fig, axes = plt.subplots(1, len(sizes), figsize=(5.2 * len(sizes), 4.6), sharey=True)
        if len(sizes) == 1:
            axes = [axes]

    for idx_ax, (ax, n) in enumerate(zip(axes, sizes)):
        sub = agg[agg["n"] == n]
        workers_all = sorted(sub["total_workers"].unique())
        ax.axhline(1.0, color="k", linestyle=":", linewidth=1.3, label="Eficiência Ideal (100%)")

        for impl, (label, fmt, color) in styles.items():
            part = sub[sub["impl"] == impl].sort_values("total_workers")
            if part.empty:
                continue
            best = part.groupby("total_workers", as_index=False)["eficiencia"].max()
            xs = [1] + best["total_workers"].tolist()
            ys = [1.0] + best["eficiencia"].tolist()
            ax.plot(xs, ys, fmt, color=color, linewidth=2.0, markersize=6, label=label)

        ax.set_title(f"N = {n} matrizes")
        ax.set_xlabel("Número Total de Workers (P × T)")
        ax.set_xticks(workers_all)
        ax.set_ylim(0, 1.15)
        if (len(sizes) == 4 and idx_ax % 2 == 0) or (len(sizes) != 4 and idx_ax == 0):
            ax.set_ylabel("Eficiência Paralela ($E = S / p$)")
        ax.legend(loc="lower left")

    fig.suptitle("Eficiência Paralela — Escalabilidade Forte (Cap. 12.5.1)", y=1.01)
    fig.tight_layout()
    fig.savefig(RESULTS_DIR / "escalabilidade_forte_eficiencia.png", bbox_inches="tight")
    plt.close(fig)

    # 3. Decomposição Computação vs Comunicação no maior N
    sub_max = agg[agg["n"] == max_n].copy()
    sub_max["label"] = sub_max.apply(config_label, axis=1)
    sub_max = sub_max.sort_values(["total_workers", "mpi_ranks", "omp_threads"])

    fig, ax = plt.subplots(figsize=(9.5, 4.8))
    x = np.arange(len(sub_max))
    comp_vals = sub_max["comp_s"].values
    comm_vals = sub_max["comm_s"].values
    total_vals = sub_max["total_s"].values

    ax.bar(x, comp_vals, width=0.58, color="#2a7b9b", label="Computação (DP + OpenMP)")
    ax.bar(x, comm_vals, width=0.58, bottom=comp_vals, color="#e07a5f", label="Comunicação MPI (MPI_Allgatherv)")

    bar_tops = np.maximum(total_vals, comp_vals + comm_vals)
    y_max = float(np.max(bar_tops))
    for idx, (top, tot, sp) in enumerate(zip(bar_tops, total_vals, sub_max["speedup"].values)):
        ax.text(idx, top + y_max * 0.02, f"{tot:.2f}s\n({sp:.2f}×)",
                ha="center", va="bottom", fontsize=8)

    ax.set_xticks(x)
    ax.set_xticklabels(sub_max["label"], rotation=22, ha="right")
    ax.set_ylabel("Tempo de Execução (segundos)")
    ax.set_title(f"Tempo de Computação vs. Comunicação MPI (N = {max_n} matrizes)")
    ax.set_ylim(0, y_max * 1.22)
    ax.legend()
    fig.tight_layout()
    fig.savefig(RESULTS_DIR / "comparativo_hibrido_tempo.png", bbox_inches="tight")
    plt.close(fig)

    # Imprime tabela resumo em Markdown
    print(f"\n### Resumo Escalabilidade Forte (N = {max_n})")
    print("| Configuração | Workers (P×T) | Tempo Total (s) | Comp (s) | Comm MPI (s) | Speedup | Eficiência |")
    print("| :--- | :---: | :---: | :---: | :---: | :---: | :---: |")
    for _, r in sub_max.iterrows():
        print(
            f"| {r['label']} | {int(r['total_workers'])} | "
            f"{r['total_s']:.4f} | {r['comp_s']:.4f} | {r['comm_s']:.4f} | "
            f"{r['speedup']:.2f}× | {r['eficiencia']*100:.1f}% |"
        )


def plot_weak_scaling(df: pd.DataFrame) -> None:
    agg = aggregate(df)
    base_time = agg[agg["impl"] == "serial"]["total_s"].iloc[0]
    agg["eficiencia_fraca"] = base_time / agg["total_s"]
    agg["label"] = agg.apply(config_label, axis=1)
    agg = agg.sort_values(["total_workers", "mpi_ranks", "omp_threads"])

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11.5, 4.6))
    x = np.arange(len(agg))
    xlabels = [f"{r['label']}\n(N={int(r['n'])})" for _, r in agg.iterrows()]

    ax1.bar(x, agg["comp_s"], width=0.58, color="#2a7b9b", label="Computação")
    ax1.bar(x, agg["comm_s"], width=0.58, bottom=agg["comp_s"], color="#e07a5f", label="Comunicação MPI")
    ax1.axhline(base_time, color="k", linestyle=":", linewidth=1.3, label=f"Tempo Base Ideal ({base_time:.2f}s)")
    ax1.set_xticks(x)
    ax1.set_xticklabels(xlabels, rotation=25, ha="right", fontsize=8)
    ax1.set_ylabel("Tempo de Execução (segundos)")
    ax1.set_title("Escalabilidade Fraca: Tempo ($N^3 / p \\approx$ constante)")
    ax1.legend()

    eff_pct = agg["eficiencia_fraca"].values * 100.0
    eff_ylim = max(120.0, float(np.max(eff_pct)) * 1.18)
    ax2.bar(x, eff_pct, width=0.58, color="#3d9970")
    ax2.axhline(100.0, color="k", linestyle=":", linewidth=1.3, label="Eficiência Ideal (100%)")
    for idx, eff in enumerate(eff_pct):
        ax2.text(idx, eff + eff_ylim * 0.015, f"{eff:.1f}%", ha="center", va="bottom", fontsize=8)
    ax2.set_xticks(x)
    ax2.set_xticklabels(xlabels, rotation=25, ha="right", fontsize=8)
    ax2.set_ylabel("Eficiência Fraca (%)")
    ax2.set_ylim(0, eff_ylim)
    ax2.set_title("Escalabilidade Fraca: Eficiência ($T_1 / T_p$)")
    ax2.legend()

    fig.suptitle("Análise de Escalabilidade Fraca — Parentetização Ótima de Matrizes", y=1.02)
    fig.tight_layout()
    fig.savefig(RESULTS_DIR / "escalabilidade_fraca.png", bbox_inches="tight")
    plt.close(fig)

    print("\n### Resumo Escalabilidade Fraca (Trabalho constante por worker)")
    print("| Configuração | N | Workers | Tempo Total (s) | Comm MPI (s) | Eficiência Fraca |")
    print("| :--- | :---: | :---: | :---: | :---: | :---: |")
    for _, r in agg.iterrows():
        print(
            f"| {r['label']} | {int(r['n'])} | {int(r['total_workers'])} | "
            f"{r['total_s']:.4f} | {r['comm_s']:.4f} | {r['eficiencia_fraca']*100:.1f}% |"
        )


def main() -> None:
    if STRONG_CSV.exists():
        plot_strong_scaling(pd.read_csv(STRONG_CSV))
    if WEAK_CSV.exists():
        plot_weak_scaling(pd.read_csv(WEAK_CSV))
    print(f"\nGráficos salvos em {RESULTS_DIR}")


if __name__ == "__main__":
    main()
