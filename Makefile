CFLAGS = -g -O3 -std=c99 -D_DEFAULT_SOURCE -pedantic -Wall -Wextra -Wno-unused-parameter
PREFIX = /usr/local
BINDIR = $(PREFIX)/bin
LIBDIR = $(PREFIX)/lib
INCLUDEDIR = $(PREFIX)/include

HOEDOWN_CFLAGS = $(CFLAGS) -Isrc
ifneq ($(OS),Windows_NT)
	HOEDOWN_CFLAGS += -fPIC
endif

# src/hash.c calls BCryptGenRandom on Windows. MSVC picks the library
# up from the #pragma in hash.c; a MinGW link needs it spelled out.
ifeq ($(OS),Windows_NT)
HOEDOWN_LIBS = -lbcrypt
endif

ifdef COVERAGE
HOEDOWN_CFLAGS := $(HOEDOWN_CFLAGS) -coverage
endif

SONAME = -soname
ifeq ($(shell uname -s),Darwin)
	SONAME = -install_name
endif

HOEDOWN_SRC=\
	src/autolink.o \
	src/buffer.o \
	src/context_test.o \
	src/document.o \
	src/escape.o \
	src/html.o \
	src/html_blocks.o \
	src/html5_blocks.o \
	src/html_smartypants.o \
	src/stack.o \
	src/hash.o \
	src/version.o

.PHONY:		all test test-pl clean

all:		libhoedown.so libhoedown.a hoedown smartypants

# Libraries

libhoedown.so: libhoedown.so.3
	ln -f -s $^ $@

libhoedown.so.3: $(HOEDOWN_SRC)
	$(CC) -Wl,$(SONAME),$(@F) -shared $^ $(LDFLAGS) $(HOEDOWN_LIBS) -o $@

libhoedown.a: $(HOEDOWN_SRC)
	$(AR) rcs libhoedown.a $^

# Executables

hoedown: bin/hoedown.o $(HOEDOWN_SRC)
	$(CC) $(HOEDOWN_CFLAGS) $^ $(LDFLAGS) $(HOEDOWN_LIBS) -o $@

smartypants: bin/smartypants.o $(HOEDOWN_SRC)
	$(CC) $(HOEDOWN_CFLAGS) $^ $(LDFLAGS) $(HOEDOWN_LIBS) -o $@

# Perfect hashing

src/html_blocks.c: html_block_names.gperf
	gperf -L ANSI-C -N hoedown_find_block_tag -c -C -E -S 1 --ignore-case -m100 $^ > $@

src/html5_blocks.c: html5_block_names.gperf
	gperf -L ANSI-C -N hoedown_find_html5_block_tag -c -C -E -S 1 --ignore-case -m100 $^ > $@

# Testing

test: hoedown
	python test/runner.py

test-pl: hoedown
	perl test/MarkdownTest_1.0.3/MarkdownTest.pl \
		--script=./hoedown --testdir=test/MarkdownTest_1.0.3/Tests --tidy

test-issues-65: libhoedown.so
	$(CXX) -fsanitize=address -g -O0 -o ./test/issues_65.out test/issues_65.cpp -I./src -L./ -Wl,-rpath,./ -lhoedown
	./test/issues_65.out

ISSUE67_SRC = \
	src/autolink.c \
	src/buffer.c \
	src/document.c \
	src/escape.c \
	src/html.c \
	src/html_blocks.c \
	src/html5_blocks.c \
	src/html_smartypants.c \
	src/stack.c \
	src/hash.c \
	src/version.c

test-issues-67: test/issues_67.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address,undefined \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/issues_67.out test/issues_67.c $(ISSUE67_SRC)
	UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ./test/issues_67.out

test-htmlblock-window: test/htmlblock_window.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address,undefined \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/htmlblock_window.out test/htmlblock_window.c $(ISSUE67_SRC)
	UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ./test/htmlblock_window.out

SMARTYPANTS_SRC = \
	src/buffer.c \
	src/escape.c \
	src/html.c \
	src/html_blocks.c \
	src/html5_blocks.c \
	src/html_smartypants.c \
	src/hash.c \
	src/version.c

test-smartypants-bounds: test/smartypants_bounds.c $(SMARTYPANTS_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/smartypants_bounds.out test/smartypants_bounds.c $(SMARTYPANTS_SRC)
	ASAN_OPTIONS=halt_on_error=1 ./test/smartypants_bounds.out

test-radio-list-leak: test/radio_list_leak.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/radio_list_leak.out test/radio_list_leak.c $(ISSUE67_SRC)
	ASAN_OPTIONS=detect_leaks=1 ./test/radio_list_leak.out

test-buffer-prefix: test/buffer_prefix.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/buffer_prefix.out test/buffer_prefix.c $(ISSUE67_SRC)
	ASAN_OPTIONS=halt_on_error=1 ./test/buffer_prefix.out

test-link-ref-collision: test/link_ref_collision.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/link_ref_collision.out test/link_ref_collision.c $(ISSUE67_SRC)
	ASAN_OPTIONS=halt_on_error=1 ./test/link_ref_collision.out

test-toc-header-empty: test/toc_header_empty.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/toc_header_empty.out test/toc_header_empty.c $(ISSUE67_SRC)
	ASAN_OPTIONS=detect_leaks=1 ./test/toc_header_empty.out

test-reference-index: test/reference_index.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address,undefined \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/reference_index.out test/reference_index.c $(ISSUE67_SRC)
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ./test/reference_index.out

test-rendering: test/rendering.c $(ISSUE67_SRC)
	clang -g -O0 -std=c99 -D_DEFAULT_SOURCE -fsanitize=address,undefined \
		-fno-omit-frame-pointer -Isrc -Wno-static-in-inline \
		-o ./test/rendering.out test/rendering.c $(ISSUE67_SRC)
	UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ./test/rendering.out

# Housekeeping

clean:
	$(RM) src/*.o bin/*.o
	$(RM) libhoedown.so libhoedown.so.3 libhoedown.a
	$(RM) hoedown smartypants hoedown.exe smartypants.exe
	$(RM) bin/*.gc* src/*.gc* *.gcov

# Installing

install:
	install -m755 -d $(DESTDIR)$(LIBDIR)
	install -m755 -d $(DESTDIR)$(BINDIR)
	install -m755 -d $(DESTDIR)$(INCLUDEDIR)

	install -m644 libhoedown.a $(DESTDIR)$(LIBDIR)
	install -m755 libhoedown.so.3 $(DESTDIR)$(LIBDIR)
	ln -f -s libhoedown.so.3 $(DESTDIR)$(LIBDIR)/libhoedown.so

	install -m755 hoedown $(DESTDIR)$(BINDIR)
	install -m755 smartypants $(DESTDIR)$(BINDIR)

	install -m755 -d $(DESTDIR)$(INCLUDEDIR)/hoedown
	install -m644 src/*.h $(DESTDIR)$(INCLUDEDIR)/hoedown

# Generic object compilations

%.o: %.c
	$(CC) $(HOEDOWN_CFLAGS) -c -o $@ $<

src/html_blocks.o: src/html_blocks.c
	$(CC) $(HOEDOWN_CFLAGS) -Wno-static-in-inline -c -o $@ $<
