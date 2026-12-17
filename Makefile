# =============================================================================
# Makefile for the Citu compiler (C++17)
# =============================================================================
#   make            build bin/citu, bin/cvm, bin/citu-objdump, bin/citu-ld, bin/citu-ide
#   make ide        build and start Citu Studio on http://localhost:8080
#   make examples   compile and run every example with its input from Presentation/inputs
#   make clean
#
# The folders have spaces in their names ("Phase 1 Code" ...), which make's
# own pattern rules cannot handle, so the compile step is a small shell loop:
# a .cpp file is recompiled when it, or any header, is newer than its object.
# =============================================================================
CXX      ?= clang++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
HOME_DIR := $(abspath .)
DEFINES  := -DCITU_HOME='"$(HOME_DIR)"' -DCITU_RUNTIME_DIR='"$(HOME_DIR)/Phase 6 Code/runtime"'

SOURCE_DIRS := "Phase 1 Code" "Phase 1 Code/Shared" "Phase 2 Code" "Phase 3 Code" "Phase 4 Code" \
               "Phase 5 Code" "Phase 6 Code" "Phase 6 Code/Driver"
HEADER_DIRS := "Phase 1 Code" "Phase 2 Code" "Phase 3 Code" "Phase 4 Code" "Phase 5 Code" "Phase 6 Code" "Presentation"
MAINS       := -e Driver_CituMain -e Driver_CvmMain -e Driver_ObjDumpMain -e Driver_LinkerMain

all: tools ide-binary

# Compile every out-of-date .cpp file in the folders given as $(1).
define compile
	@mkdir -p obj
	@for Dir in $(1); do for Src in "$$Dir"/*.cpp; do \
	  Obj="obj/$$(printf '%s' "$${Src%.cpp}" | tr ' /' '__').o"; \
	  if [ ! -f "$$Obj" ] || [ "$$Src" -nt "$$Obj" ] || \
	     [ -n "$$(find $(HEADER_DIRS) -name '*.hpp' -newer "$$Obj" | head -n 1)" ]; then \
	    echo "  CXX  $$Src"; \
	    $(CXX) $(CXXFLAGS) $(DEFINES) -c "$$Src" -o "$$Obj" || exit 1; \
	  fi; \
	done; done
endef

library:
	$(call compile,$(SOURCE_DIRS))

tools: library
	@mkdir -p bin
	@Lib=$$(ls obj/*.o | grep -v $(MAINS) -e Presentation_); \
	for Pair in citu:CituMain cvm:CvmMain citu-objdump:ObjDumpMain citu-ld:LinkerMain; do \
	  Name=$${Pair%%:*}; Main=$${Pair##*:}; \
	  echo "  LINK bin/$$Name"; \
	  $(CXX) $(CXXFLAGS) obj/Phase_6_Code_Driver_$$Main.o $$Lib -o bin/$$Name || exit 1; \
	done

ide-binary: library
	$(call compile,"Presentation")
	@mkdir -p bin
	@echo "  LINK bin/citu-ide"
	@$(CXX) $(CXXFLAGS) $$(ls obj/*.o | grep -v $(MAINS)) -o bin/citu-ide

ide: all
	./bin/citu-ide

examples: tools
	@for Program in Presentation/examples/*.citu; do \
	  Name=$$(basename "$$Program" .citu); echo "== $$Name"; \
	  ./bin/citu "$$Program" --run -O2 --input "Presentation/inputs/$$Name.txt" || exit 1; \
	done

clean:
	rm -rf obj bin build

.PHONY: all library tools ide-binary ide examples clean
