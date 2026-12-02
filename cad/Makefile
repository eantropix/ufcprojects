CXX      := g++
MPICXX   := mpic++
CXXFLAGS := -O3 -std=c++17 -Wall -Wextra
OMPFLAGS := -fopenmp

BIN_DIR  := bin
SRC_DIR  := src
COMMON   := $(SRC_DIR)/mcm_common.hpp

TARGETS  := $(BIN_DIR)/mcm_serial $(BIN_DIR)/mcm_omp $(BIN_DIR)/mcm_hybrid

.PHONY: all clean

all: $(TARGETS)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(BIN_DIR)/mcm_serial: $(SRC_DIR)/mcm_serial.cpp $(COMMON) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

$(BIN_DIR)/mcm_omp: $(SRC_DIR)/mcm_omp.cpp $(COMMON) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $(OMPFLAGS) $< -o $@

$(BIN_DIR)/mcm_hybrid: $(SRC_DIR)/mcm_hybrid.cpp $(COMMON) | $(BIN_DIR)
	$(MPICXX) $(CXXFLAGS) -DOMPI_SKIP_MPICXX $(OMPFLAGS) $< -o $@

clean:
	rm -rf $(BIN_DIR)
