MPICC ?= mpicc
CC ?= cc
AR ?= ar
CFLAGS ?= -O3 -g -std=c99 -Wall -Wextra -Wpedantic
CPPFLAGS += -Iinclude -Isrc
LDFLAGS ?=
BUILD ?= build
LIBOBJ = $(BUILD)/ohio.o $(BUILD)/layout.o
.PHONY: all clean test test-layout sanitize-layout
all: $(BUILD)/libohio.a $(BUILD)/ohio_bench $(BUILD)/test_mpi $(BUILD)/transpose
$(BUILD):
	mkdir -p $@
$(BUILD)/ohio.o: src/ohio.c include/ohio.h src/layout.h | $(BUILD)
	$(MPICC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/layout.o: src/layout.c src/layout.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
$(BUILD)/libohio.a: $(LIBOBJ)
	$(AR) rcs $@ $^
$(BUILD)/ohio_bench: src/bench.c $(BUILD)/libohio.a
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $< $(BUILD)/libohio.a $(LDFLAGS) -o $@
$(BUILD)/test_mpi: tests/test_mpi.c $(BUILD)/libohio.a
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $< $(BUILD)/libohio.a $(LDFLAGS) -o $@
$(BUILD)/transpose: src/transpose.c $(BUILD)/libohio.a
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $< $(BUILD)/libohio.a $(LDFLAGS) -o $@
$(BUILD)/test_layout: tests/test_layout.c src/layout.c src/layout.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_layout.c src/layout.c $(LDFLAGS) -o $@
test-layout: $(BUILD)/test_layout
	./$(BUILD)/test_layout
sanitize-layout:
	$(MAKE) BUILD=build-sanitize CFLAGS='-O1 -g -std=c99 -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer' LDFLAGS='-fsanitize=address,undefined' test-layout
test: all test-layout
	python3 scripts/test_mpi.py
clean:
	rm -rf build build-sanitize

# Explicitly separate in-process test-double execution from real MPI tests.
# This compiles the UNMODIFIED production source and test payload/oracle.
.PHONY: model model-sanitize
model: $(BUILD)/test_model
$(BUILD)/test_model: tests/mpi_model/model.c tests/mpi_model/mpi.h tests/test_mpi.c src/ohio.c src/layout.c | $(BUILD)
	$(CC) -Itests/mpi_model -Iinclude -Isrc $(CFLAGS) -std=c11 -Dmain=ohio_test_main -c tests/test_mpi.c -o $(BUILD)/model_test.o
	$(CC) -Itests/mpi_model -Iinclude -Isrc $(CFLAGS) -std=c11 tests/mpi_model/model.c src/ohio.c src/layout.c $(BUILD)/model_test.o $(LDFLAGS) -pthread -o $@
model-sanitize:
	$(MAKE) CC=clang BUILD=build-model-sanitize CFLAGS='-O1 -g -std=c11 -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer' LDFLAGS='-fsanitize=address,undefined' model
