# mdview

A small C99 CLI that turns Markdown into readable terminal output, with wrapped
paragraphs, styled text, and tables that fit the terminal. It uses a bundled
[MD4C 0.5.2 parser](https://github.com/mity/md4c/tree/release-0.5.2) and has no
runtime dependencies beyond the standard C library.

## Build

Run `make`, or compile directly with a C99 compiler:

```sh
cc -std=c99 -Isrc -Ivendor/md4c \
  src/main.c src/platform.c src/input.c src/output.c src/text.c src/render.c \
  vendor/md4c/md4c.c vendor/md4c/entity.c -o mdview
```

On Windows, use a C99 compiler such as MinGW-w64 GCC and the same source list,
with `-o mdview.exe`. Windows support has not been tested.

Use `-DMDVIEW_PORTABLE` for a standard C99 build without OS adapters. It defaults
to 80 columns and disables automatic color.

## Use

```sh
./mdview README.md
./mdview --width 100 README.md
./mdview --color always README.md | less -R
cat README.md | ./mdview
./mdview --plain --width 40 tests/fixtures/showcase.md
```

Read one file, `-`, or stdin when no file is given. Use `--` before a filename
that starts with `-`. `--help` and `--version` provide command information.
Both `--width 100` and `--width=100` work; widths range from 1 to 10000.

Width is detected from stdout when attached to a terminal, otherwise it is 80.
`--color auto` enables styles on a compatible terminal. `NO_COLOR` disables
automatic styles, including when it is set to an empty value. Explicit
`--color always` overrides `NO_COLOR`; `--color never` disables styling.
`--plain` disables generated ANSI styles regardless of other color flags.
Plain output retains heading rules, code backticks, indentation, and table borders.

Rendered content goes to stdout and diagnostics to stderr. Exit statuses are
0 for success (including a closed downstream pipe on POSIX), 1 for I/O or
parsing failures, and 2 for invalid CLI arguments.

## Rendering

- Paragraphs wrap by terminal display columns; long tokens split when needed.
  Explicit Markdown hard breaks start a new line.
- Headings omit the source `#` markers and use bold styling. Level-one titles
  have a full-width banner; level-two headings have an underline. Emphasis,
  strong text, strike-through, links, and code use ANSI styles.
- Lists are inset by two spaces per level and use `•` bullets or ordered numbers.
  Wrapped lines align with the item text. Ordered lists preserve their starting
  number; nested lists, task checkboxes, block quotes, and horizontal rules retain
  visible structure.
- Links show `label (destination)`. A destination matching its label is shown
  once. Images show alt text and their source; images are not displayed.
- Fenced and indented code use a four-space display indent. Original indentation
  and newlines are preserved; tabs expand at four-column stops. Code lines may
  exceed the selected width.
- Tables use ASCII borders, an `=` header separator, left/center/right alignment,
  styled cells, and multiline wrapping. At narrow widths, rows become
  `Header: value` entries.
- Named and numeric character entities are decoded. Invalid UTF-8, terminal
  control characters, and bidi overrides become `�`. Prose tabs become spaces;
  input escape sequences are never passed through to the terminal.

The input document is read into memory before rendering.

## Development

Tests require Python 3; linting requires clang-tidy and uses `.clang-tidy`.

```sh
make test
make lint
```

To test another executable, run `python3 tests/test_cli.py PATH`. Set
`MDVIEW_TEST_PORTABLE=1` when testing a portable build.

Sanitizer build with Clang:

```sh
mkdir -p build
clang -std=c99 -O1 -g -Wall -Wextra -Wpedantic \
  -fsanitize=address,undefined -fno-omit-frame-pointer -Isrc -Ivendor/md4c \
  src/main.c src/platform.c src/input.c src/output.c src/text.c src/render.c \
  vendor/md4c/md4c.c vendor/md4c/entity.c -o build/mdview-sanitize
python3 tests/test_cli.py build/mdview-sanitize
```

`tools/fuzz_render.c` provides a Linux libFuzzer harness. Build it with Clang's
`-fsanitize=fuzzer,address,undefined`, `src/output.c`, `src/text.c`, `src/render.c`,
and the two bundled MD4C `.c` files, using the same include paths.

Dependency versions, licenses, and regeneration instructions are recorded in
the [MD4C](vendor/md4c/README.md) and [Unicode](vendor/unicode/README.md) docs.
