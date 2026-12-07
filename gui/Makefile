# ============================================================================
# Qwen4-35B-A3B Standalone Native GTK3 GUI & Z420 Agent Harness Bus Makefile
# Target CPU: Intel Xeon E5-2697 v2 (Ivy Bridge-EP, AVX1+F16C, NO AVX2/FMA/BMI2)
# Zero libgtk-3-dev headers required (links directly to system GTK3 .so ABI).
# ============================================================================

CPU_ARCH        ?= ivybridge
CXX             := g++
CXXFLAGS        := -std=c++17 -O3 -s -Wall -Wextra -Werror \
                   -march=$(CPU_ARCH) -mtune=$(CPU_ARCH) \
                   -mavx -msse4.2 -mf16c -mno-avx2 -mno-fma

GTK3_LIBS       := /usr/lib/x86_64-linux-gnu/libgtk-3.so.0 \
                   /usr/lib/x86_64-linux-gnu/libgdk-3.so.0 \
                   /usr/lib/x86_64-linux-gnu/libgobject-2.0.so.0 \
                   /usr/lib/x86_64-linux-gnu/libglib-2.0.so.0 \
                   -lpthread

QWEN4_NOTE_BIN  := /home/tom/.local/bin/qwen4-note
BUS_CLI_BIN     := /home/tom/.local/bin/z420-agent-bus

.PHONY: all install test test-live isa-check clean

all: $(BUS_CLI_BIN) $(QWEN4_NOTE_BIN)

$(BUS_CLI_BIN): z420_agent_bus_cli.cpp z420_agent_bus.hpp mini_json.hpp
	mkdir -p /home/tom/.local/bin
	$(CXX) $(CXXFLAGS) z420_agent_bus_cli.cpp -lpthread -o $(BUS_CLI_BIN)

$(QWEN4_NOTE_BIN): qwen4_note.cpp z420_agent_bus.hpp mini_json.hpp mini_mcp.hpp
	mkdir -p /home/tom/.local/bin
	$(CXX) $(CXXFLAGS) qwen4_note.cpp $(GTK3_LIBS) -o $(QWEN4_NOTE_BIN)

test: all
	$(BUS_CLI_BIN) self-test
	$(QWEN4_NOTE_BIN) --self-test

test-live: all
	$(QWEN4_NOTE_BIN) --self-test-live

isa-check: all
	@for b in $(BUS_CLI_BIN) $(QWEN4_NOTE_BIN); do \
	  cnt=$$(objdump -d "$$b" | grep -E '\b(vfmadd|vfmsub|vfnmadd|vfnmsub|vpermd|vpermq|vpgather|vpblendd|vpbroadcast|bzhi|mulx|pdep|pext|rorx|sarx|shlx|shrx)\b' | wc -l); \
	  echo "$$b: banned_isa=$$cnt"; \
	  test "$$cnt" -eq 0; \
	done

clean:
	rm -f $(QWEN4_NOTE_BIN) $(BUS_CLI_BIN)
