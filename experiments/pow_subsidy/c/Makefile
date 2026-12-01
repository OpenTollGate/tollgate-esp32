CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2
LDLIBS ?= -lmbedcrypto
CC ?= cc

HERE := $(dir $(lastword $(MAKEFILE_LIST)))
ROOT := $(HERE)/..
BIN := $(HERE)build

.PHONY: all test vectors clean

all: test vectors

$(BIN):
	mkdir -p $(BIN)

$(BIN)/test_subs_pow: $(HERE)test_subs_pow.c $(HERE)subs_pow.c $(HERE)subs_pow.h | $(BIN)
	$(CC) $(CFLAGS) -I$(HERE) -o $@ $(HERE)test_subs_pow.c $(HERE)subs_pow.c $(LDLIBS)

$(BIN)/test_vectors: $(HERE)test_vectors.c $(HERE)subs_pow.c $(HERE)subs_pow.h | $(BIN)
	$(CC) $(CFLAGS) -I$(HERE) -o $@ $(HERE)test_vectors.c $(HERE)subs_pow.c $(LDLIBS)

$(ROOT)/vectors.txt: $(ROOT)/gen_vectors.py
	python3 $(ROOT)/gen_vectors.py > $@

test: $(BIN)/test_subs_pow $(BIN)/test_vectors $(ROOT)/vectors.txt
	$(BIN)/test_subs_pow
	$(BIN)/test_vectors $(ROOT)/vectors.txt

clean:
	rm -rf $(BIN)
