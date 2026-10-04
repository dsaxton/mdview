CC = cc
CFLAGS = -O2 -std=c99 -Wall -Wextra -Wpedantic
CPPFLAGS = -Isrc -Ivendor/md4c
SOURCES = src/main.c src/platform.c src/input.c src/output.c src/text.c src/render.c vendor/md4c/md4c.c vendor/md4c/entity.c
HEADERS = src/mdview.h src/widths.h vendor/md4c/md4c.h vendor/md4c/entity.h

mdview: $(SOURCES) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $(SOURCES) $(LDLIBS) -o $@

test: mdview
	python3 tests/test_cli.py ./mdview

lint:
	clang-tidy --quiet src/*.c tools/fuzz_render.c -- -std=c99 -Wall -Wextra -Wpedantic -Isrc -isystem vendor/md4c
	@if getconf GNU_LIBC_VERSION >/dev/null 2>&1; then \
	  clang-tidy --quiet tests/partial_read.c -- -std=c99 -D_GNU_SOURCE -Wall -Wextra -Wpedantic -Isrc -isystem vendor/md4c; \
	fi

clean:
	rm -f mdview

.PHONY: test lint clean
