# ============================================================================
# Optional Native Linux GTK3 GUIs for sFNX Pascal GP102
# Default Host ISA: Intel Ivy Bridge (Xeon E5 v2) & newer
#   - Uses AVX1 + SSE4.2 + F16C ONLY (NO AVX2, FMA3, BMI2, or AVX-512)
#   - Runs cleanly on Xeon E5 v2 (2013) and all newer x86-64 CPUs
# Zero libgtk-3-dev headers required (links directly to system GTK3 .so ABI).
# ============================================================================

CXX             := g++
HOST_ISA        ?= -march=ivybridge -mtune=ivybridge -mavx -msse4.2 -mf16c -mno-avx2 -mno-fma
CXXFLAGS        := -std=c++17 -O3 -s -Wall -Wextra -Werror $(HOST_ISA)

GTK3_LIBDIR     := $(firstword $(wildcard /usr/lib/x86_64-linux-gnu /usr/lib64 /usr/lib))
GTK3_LIBS       := $(GTK3_LIBDIR)/libgtk-3.so.0 \
                   $(GTK3_LIBDIR)/libgdk-3.so.0 \
                   $(GTK3_LIBDIR)/libgobject-2.0.so.0 \
                   $(GTK3_LIBDIR)/libglib-2.0.so.0 \
                   -lpthread

PREFIX          ?= $(HOME)/.local
RACE_GUI_BIN    := ../bin/sfnx-gui
QWEN4_NOTE_BIN  := $(PREFIX)/bin/qwen4-note
BUS_CLI_BIN     := $(PREFIX)/bin/z420-agent-bus

.PHONY: race-gui install-race-gui test-race-gui test-race-gui-live isa-check-race all test test-live isa-check clean

# --- Portable Race-Only Optional Linux GUI (Zero DevVault dependency) ---
race-gui: $(RACE_GUI_BIN)

$(RACE_GUI_BIN): sfnx_gui.cpp mini_json.hpp
	mkdir -p ../bin
	$(CXX) $(CXXFLAGS) sfnx_gui.cpp $(GTK3_LIBS) -o $(RACE_GUI_BIN)

install-race-gui: $(RACE_GUI_BIN)
	mkdir -p $(PREFIX)/bin
	install -m 0755 $(RACE_GUI_BIN) $(PREFIX)/bin/sfnx-gui

test-race-gui: $(RACE_GUI_BIN)
	$(RACE_GUI_BIN) --self-test

test-race-gui-live: $(RACE_GUI_BIN)
	$(RACE_GUI_BIN) --self-test-live

isa-check-race: $(RACE_GUI_BIN)
	@cnt=$$(objdump -d "$(RACE_GUI_BIN)" | grep -E '\b(vfmadd|vfmsub|vfnmadd|vfnmsub|vpermd|vpermq|vpgather|vpblendd|vpbroadcast|bzhi|mulx|pdep|pext|rorx|sarx|shlx|shrx|vmovdqu64|vpaddd.*zmm)\b' | wc -l); \
	echo "$(RACE_GUI_BIN): banned_isa=$$cnt"; \
	test "$$cnt" -eq 0

# --- Z420 Local Studio Targets (with DevVault Proxy & Harness Bus) ---
all: $(RACE_GUI_BIN) $(BUS_CLI_BIN) $(QWEN4_NOTE_BIN)

$(BUS_CLI_BIN): z420_agent_bus_cli.cpp z420_agent_bus.hpp mini_json.hpp
	mkdir -p $(PREFIX)/bin
	$(CXX) $(CXXFLAGS) z420_agent_bus_cli.cpp -lpthread -o $(BUS_CLI_BIN)

$(QWEN4_NOTE_BIN): qwen4_note.cpp z420_agent_bus.hpp mini_json.hpp mini_mcp.hpp
	mkdir -p $(PREFIX)/bin
	$(CXX) $(CXXFLAGS) qwen4_note.cpp $(GTK3_LIBS) -o $(QWEN4_NOTE_BIN)

test: all
	$(RACE_GUI_BIN) --self-test
	$(BUS_CLI_BIN) self-test
	$(QWEN4_NOTE_BIN) --self-test

test-live: all
	$(RACE_GUI_BIN) --self-test-live
	$(QWEN4_NOTE_BIN) --self-test-live

isa-check: all
	@for b in $(RACE_GUI_BIN) $(BUS_CLI_BIN) $(QWEN4_NOTE_BIN); do \
	  cnt=$$(objdump -d "$$b" | grep -E '\b(vfmadd|vfmsub|vfnmadd|vfnmsub|vpermd|vpermq|vpgather|vpblendd|vpbroadcast|bzhi|mulx|pdep|pext|rorx|sarx|shlx|shrx)\b' | wc -l); \
	  echo "$$b: banned_isa=$$cnt"; \
	  test "$$cnt" -eq 0; \
	done

clean:
	rm -f $(RACE_GUI_BIN)
