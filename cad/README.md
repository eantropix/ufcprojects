# Parentetização Ótima de Matrizes — Paralelismo Híbrido em Dois Níveis (MPI + OpenMP)

**Disciplina:** Computação de Alto Desempenho (CK0148) — Departamento de Computação, UFC (2026)  
**Referência:** Grama, Gupta, Karypis & Kumar — *Introduction to Parallel Computing* (2ª ed.), **Capítulo 12 (Programação Dinâmica), Seção 12.5.1 (*The Optimal Matrix-Parenthesization Problem*)**.

Este repositório implementa o estudo de caso de **Programação Dinâmica Não-Serial Poliádica** utilizando **dois níveis de paralelismo** (**MPI** para memória distribuída entre nós + **OpenMP** para memória compartilhada intra-nó), empacotado em um **cluster virtual Docker Compose de 4 nós** pronto para ser executado do zero em qualquer computador com Docker.

---

## 1. Formulação do Problema (Cap. 12, Seção 12.5.1)

Dada uma cadeia de $n$ matrizes $A_1, A_2, \dots, A_n$ com dimensões $r_0 \times r_1, r_1 \times r_2, \dots, r_{n-1} \times r_n$, o objetivo é encontrar a parentetização que minimiza o número total de multiplicações escalares.

Usando indexação base-0 (matriz $A_i$ de dimensão $r_i \times r_{i+1}$), a equação funcional de programação dinâmica (Equação 12.7 do livro) é:

$$C[i, j] = \begin{cases} 0 & \text{se } i = j \\ \displaystyle\min_{i \le k < j} \Big( C[i, k] + C[k+1, j] + r_i \cdot r_{k+1} \cdot r_{j+1} \Big) & \text{se } i < j \end{cases}$$

- **Classificação no Cap. 12:** **Não-serial** (subproblemas na diagonal $l$ dependem de todas as diagonais anteriores $0 \dots l-1$) e **Poliádica** (a função de composição combina dois termos recursivos: $C[i,k]$ e $C[k+1,j]$).
- **Complexidade Sequencial:** $W = \sum_{l=1}^{n-1} (n - l) \cdot l = \frac{n^3 - n}{6} = \Theta(n^3)$ operações, com tabela de tamanho $\Theta(n^2)$.

---

## 2. Arquitetura Paralela em Dois Níveis (MPI + OpenMP)

O projeto disponibiliza três binários C++17 (em `src/`) para comparação justa:
- `bin/mcm_serial` — linha de base sequencial pura (`-O3`, sem sobrecarga de MPI/OpenMP).
- `bin/mcm_omp` — paralelismo em memória compartilhada puro (**OpenMP**).
- `bin/mcm_hybrid` — implementação principal híbrida de **2 níveis (MPI + OpenMP)**.

### Nível 1 — Memória Distribuída (MPI)
- **Varredura por diagonais $l = 1 \dots n-1$:** Na diagonal $l$, existem $m = n - l$ subproblemas independentes $(i, i+l)$, cada um exigindo exatamente $l$ avaliações de $k$.
- **Particionamento Balanceado da Diagonal Ativa:** Em vez de particionar colunas estaticamente (o que gera desbalanceamento à medida que as diagonais encolhem), particionamos os $m = n - l$ subproblemas ativos em blocos contíguos de tamanho $\lfloor m/P \rfloor$ ou $\lceil m/P \rceil$ entre os $P$ processos MPI. Isso garante desbalanceamento de **no máximo 1 célula** em todas as diagonais.
- **Comunicação Coletiva (`MPI_Allgatherv`):** Como os blocos locais são contíguos, cada diagonal é sincronizada em uma única operação coletiva `MPI_Allgatherv` (correspondendo ao *all-to-all broadcast* da Seção 12.5.1). Apenas os custos (`uint64_t`) são transmitidos durante a execução de benchmark; os índices de corte $S[i,j]$ só são coletados quando `--print-parens` é solicitado.
- **Segurança de Threads:** Inicialização com `MPI_Init_thread(..., MPI_THREAD_FUNNELED, ...)` — somente a thread mestre de cada processo invoca rotinas MPI fora das regiões paralelas OpenMP.

### Nível 2 — Memória Compartilhada (OpenMP) e Localidade de Cache
- **Paralelismo Adaptativo em Dois Regimes (Seção 12.6):**
  - **Regime A (diagonais largas, `local_m >= T`):** `#pragma omp parallel for schedule(static)` sobre as células atribuídas ao rank MPI (carga uniforme por célula, sobrecarga mínima de escalonamento).
  - **Regime B (ápice da tabela, `local_m < T` e `l >= 256`):** Nas últimas diagonais há poucas células, mas cada célula possui $\Theta(n)$ pontos de corte $k$. O algoritmo alterna automaticamente para **paralelismo intra-célula** (redução paralela sobre $k$ com mínimos locais por thread e junção determinística).
- **Espelhamento Transposto no Triângulo Inferior:** Ao gravar $C[i, j]$, gravamos também $C[j, i] = C[i, j]$. Assim, a leitura em coluna `C[k+1, j]` passa a ser a leitura sequencial em linha `C[j, k+1]`, tornando ambos os acessos do laço interno contíguos em memória (excelente aproveitamento de cache L1 e vetorização SIMD).

---

## 3. Modelagem Analítica de Escalabilidade (Cap. 5 e Seção 12.5.1)

Para $P$ processos MPI e $T$ threads OpenMP por processo ($p = P \cdot T$ workers totais):

$$T_P \approx \frac{n^3}{6 P T}\, t_c + (n - 1)\, t_s \log P + \frac{n^2}{2}\frac{P - 1}{P}\, t_w + T_{\text{omp}}(n, T)$$

- **Speedup:** $S = \frac{T_S}{T_P}$ e **Eficiência:** $E = \frac{S}{P \cdot T}$.
- **Razão Comunicação / Computação:** $\frac{\Theta(n^2)}{\Theta(n^3 / p)} = \Theta\!\left(\frac{p}{n}\right)$ — para $n$ suficientemente grande, o custo de comunicação torna-se uma fração arbitrariamente pequena da computação.
- **Função de Isoeficiência:** Mantendo eficiência fixa $E$, a sobrecarga de comunicação $T_o^{\text{comm}} = \Theta(P T n^2)$ exige $W = \Theta(n^3) = \Omega(P T n^2) \implies n = \Omega(P T) \implies W = \Theta((P T)^3)$.
- **Vantagem do Híbrido (MPI + OpenMP) sobre MPI Puro:** Fixando o total de workers $p = P \cdot T$, usar menos processos MPI ($P$ menor, ex. $2 \times 2$ em vez de $4 \times 1$) reduz o volume/latência do `MPI_Allgatherv` e corta o consumo total de memória RAM de $p \cdot n^2$ para $P \cdot n^2$ (as threads OpenMP compartilham a mesma tabela $C$).

---

## 4. Execução do Zero em Qualquer Computador com Docker

O ambiente usa **Docker Compose** para criar uma rede virtual `mpi-net` com 4 contêineres (`master`, `worker1`, `worker2`, `worker3`). As chaves SSH internas do cluster são geradas automaticamente no volume Docker `mpi-ssh` durante a inicialização — **não há segredos no Git nem configuração manual prévia**.

> **Pré-requisito único:** Docker com Docker Compose (`docker compose version`).

### Linux / macOS (via script `./run.sh`)

```bash
git clone <URL_DO_REPOSITORIO>
cd ufcprojects/cad

# 1. Constrói a imagem e sobe o cluster MPI de 4 nós (testa SSH + MPI automaticamente)
./run.sh up

# 2. Compila mcm_serial, mcm_omp e mcm_hybrid
./run.sh build

# 3. Executa os 32 testes automatizados de corretude (Exemplo 12.3 + múltiplos N)
./run.sh test

# 4. Executa a demonstração ao vivo (Exemplo 12.3 + comparativo em N=1024)
./run.sh demo 1024

# 5. (Opcional) Roda toda a bateria de escalabilidade forte/fraca e regera os gráficos PNG
./run.sh bench

# 6. Encerra e limpa os contêineres e o volume SSH temporário
./run.sh down
```

### Windows (PowerShell) ou Comandos `docker compose` Diretos

```powershell
cd ufcprojects\cad
docker compose up -d --build
docker compose exec -T -u mpiuser master bash -lc "cd /workspace && make clean && make"
docker compose exec -T -u mpiuser master bash -lc "cd /workspace && bash scripts/verify.sh"
docker compose exec -T -u mpiuser master bash -lc "cd /workspace && OMP_NUM_THREADS=2 mpirun --hostfile /workspace/hostfile -np 2 --map-by ppr:1:node --bind-to none -x OMP_NUM_THREADS ./bin/mcm_hybrid --example --print-parens --threads 2"
docker compose down -v
```

> **Nota técnica sobre OpenMPI em Docker:** Por padrão, o OpenMPI faz *pinning* (`--bind-to core`) de cada rank ao núcleo físico 0 do host. Quando múltiplos contêineres rodam na mesma máquina física, todos os nós colidem no mesmo núcleo 0, degradando severamente a execução híbrida. Por isso o `Dockerfile` define `OMPI_MCA_hwloc_base_binding_policy=none` e os scripts passam `--bind-to none`, garantindo distribuição livre das threads OpenMP pelos núcleos disponíveis.

---

## 5. Resultados Experimentais e Análise de Escalabilidade

Benchmarks executados no cluster Docker Compose de 4 nós (`master`, `worker1..3`) em um host **Intel Core i7-1165G7 (4 núcleos físicos / 8 threads SMT, 12 MiB cache L3, 15 GiB RAM)** — mediana de 3 execuções para $N \in \{1024, 2048, 4096\}$ e 1 execução para $N = 8192$ (`scripts/benchmark.sh`).

### Escalabilidade Forte — Evolução do Tempo e Fração de Comunicação ($p = 4$ workers)

| Tamanho $N$ | Memória / rank | Sequencial (1×1) | OpenMP (1×4) | Híbrido (2×2) | Comm Híbrido | MPI (4×1) | Comm MPI |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **1024** | 8 MiB | 0.1487 s | 0.0518 s (2.87×) | 0.0723 s (2.06×) | 0.0102 s (14.1%) | 0.0739 s (2.01×) | 0.0328 s (44.4%) |
| **2048** | 32 MiB | 1.5263 s | 0.4827 s (3.16×) | **0.5233 s (2.92×)** | **0.0486 s (9.3%)** | 0.6523 s (2.34×) | 0.1411 s (21.6%) |
| **4096** | 128 MiB | 12.3693 s | 5.2241 s (2.37×) | **5.8539 s (2.11×)** | **0.2791 s (4.8%)** | 6.2053 s (1.99×) | 0.5632 s (9.1%) |
| **8192** | 512 MiB | 97.9613 s | 44.5423 s (2.20×) | **46.2299 s (2.12×)** | **1.1901 s (2.6%)** | 47.6410 s (2.06×) | 2.6040 s (5.5%) |

### Detalhamento Completo em $N = 8192$ matrizes ($\approx 91{,}6 \times 10^9$ avaliações no laço interno)

| Configuração | Workers ($P \times T$) | Tempo Total (s) | Comp (s) | Comm MPI (s) | Speedup | Eficiência |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| Sequencial (1×1) | 1 | 97.9613 | 97.9613 | 0.0000 | 1.00× | 100.0% |
| OpenMP (1×2) | 2 | 61.3639 | 61.3639 | 0.0000 | 1.60× | 79.8% |
| MPI (2×1) | 2 | 62.0491 | 61.2445 | 0.9138 | 1.58× | 78.9% |
| OpenMP (1×4) | 4 | 44.5423 | 44.5423 | 0.0000 | 2.20× | 55.0% |
| **Híbrido (2×2)** | **4** | **46.2299** | **45.0515** | **1.1901** | **2.12×** | **53.0%** |
| MPI (4×1) | 4 | 47.6410 | 45.6345 | 2.6040 | 2.06× | 51.4% |
| OpenMP (1×8) | 8 | 49.2033 | 49.2033 | 0.0000 | 1.99× | 24.9% |
| Híbrido (2×4) | 8 | 52.4855 | 47.7988 | 5.3880 | 1.87× | 23.3% |
| Híbrido (4×2) | 8 | 54.2164 | 45.6551 | 10.0409 | 1.81× | 22.6% |

### Principais Observações (Conectando Cap. 2, Cap. 5 e Seção 12.5.1)
1. **Confirmação empírica da razão $\Theta(p/N)$:** Conforme $N$ dobra ($1024 \to 2048 \to 4096 \to 8192$), a fração de tempo gasto em comunicação MPI no **Híbrido (2×2)** cai consistentemente pela metade: **$14{,}1\% \to 9{,}3\% \to 4{,}8\% \to 2{,}6\%$**, aproximando a curva híbrida da curva OpenMP em memória compartilhada!
2. **Híbrido (2×2) supera MPI puro (4×1) em TODOS os tamanhos:** Em $N = 8192$, o Híbrido reduz a comunicação MPI em **2,2×** (`1.19 s` vs. `2.60 s`) e consome **metade da memória RAM distribuída** (`1.0 GiB` vs. `2.0 GiB`), pois as 2 threads OpenMP de cada nó compartilham a mesma tabela $C$.
3. **Efeito da hierarquia de memória (Cap. 2.2) e TDP em $N \ge 4096$:** Em $N = 2048$ (`32 MiB`), o speedup atinge `3.16×` (OpenMP) e `2.92×` (Híbrido) em 4 núcleos. Em $N = 4096$ (`128 MiB`) e $N = 8192$ (`512 MiB`), a tabela excede largamente o cache L3 compartilhado (`12 MiB`), fazendo os 4 núcleos disputarem a mesma largura de banda de DRAM, somado à queda de frequência de *Turbo Boost* (single-core ~4,7 GHz vs. all-core sustentado ~2,8–3,2 GHz no processador mobile de 28W). O mesmo efeito aparece na **Escalabilidade Fraca** ($N_0 = 1536$, $18\text{ MiB} \to 72\text{ MiB}$).
4. **Saturação de núcleos físicos ($p = 8$ em CPU de 4 núcleos / 8 threads SMT):** Como o laço interno com espelhamento transposto satura a ALU e a banda L1 com 1 thread por núcleo físico, escalar de 4 para 8 threads SMT não aumenta o throughput computacional e amplia a latência de barreira do `MPI_Allgatherv`. Em um cluster real de 4 máquinas físicas independentes, a configuração `4×4` (16 núcleos físicos e 4 barramentos de memória distintos) evitaria tanto a disputa de DRAM quanto a contenção de SMT.

### Gráficos Gerados (`results/`)

![Escalabilidade Forte — Speedup](results/escalabilidade_forte_speedup.png)

![Escalabilidade Forte — Eficiência](results/escalabilidade_forte_eficiencia.png)

![Tempo de Computação vs. Comunicação MPI](results/comparativo_hibrido_tempo.png)

![Análise de Escalabilidade Fraca](results/escalabilidade_fraca.png)

---

## 6. Estrutura de Arquivos

```text
cad/
├── Dockerfile                # Imagem Debian com g++, OpenMPI, OpenSSH e Python/matplotlib
├── docker-entrypoint.sh      # Gera chaves SSH efêmeras no volume compartilhado mpi-ssh
├── docker-compose.yml        # Cluster virtual de 4 nós (master, worker1..3) em rede mpi-net
├── hostfile                  # Definição dos nós MPI
├── Makefile                  # Compilação portável (-O3 -std=c++17)
├── run.sh                    # CLI unificada (up, build, test, demo, bench, plot, shell, down)
├── src/
│   ├── mcm_common.hpp        # CLI, gerador determinístico, Exemplo 12.3 e verificador de árvore
│   ├── mcm_serial.cpp        # Baseline sequencial com espelhamento transposto
│   ├── mcm_omp.cpp           # OpenMP adaptativo (Regime A + Regime B no ápice)
│   └── mcm_hybrid.cpp        # Híbrido 2 níveis (MPI + OpenMP) com medição Comp vs. Comm
├── scripts/
│   ├── verify.sh             # 32 testes automatizados de corretude
│   ├── benchmark.sh          # Bateria de escalabilidade forte e fraca
│   └── plot_results.py       # Geração dos gráficos em PT-BR
└── results/                  # CSVs e gráficos PNG gerados pelos benchmarks
```
