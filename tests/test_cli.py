#!/usr/bin/env python3
"""Integration checks; Python is only a development dependency."""
import errno
import os
import pathlib
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unicodedata
import unittest

BIN = str(pathlib.Path(sys.argv.pop(1) if len(sys.argv) > 1 else "./mdview").resolve())
PORTABLE = os.environ.get("MDVIEW_TEST_PORTABLE") == "1"
ANSI = re.compile(r"\x1b\[[0-9;]*m")


def run(source="", *args, env=None):
    data = source.encode() if isinstance(source, str) else source
    variables = os.environ.copy()
    variables.pop("NO_COLOR", None)
    if env:
        variables.update(env)
    return subprocess.run([BIN, *args], input=data, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, env=variables, timeout=10)


def display_width(line):
    result = 0
    for char in ANSI.sub("", line):
        if unicodedata.category(char) in {"Mn", "Me", "Cf"}:
            continue
        result += 2 if unicodedata.east_asian_width(char) in {"W", "F"} else 1
    return result


class CLI(unittest.TestCase):
    def rendered(self, source, *args, **kwargs):
        process = run(source, *args, **kwargs)
        self.assertEqual(process.returncode, 0, process.stderr.decode(errors="replace"))
        self.assertEqual(process.stderr, b"")
        return process.stdout.decode()

    def check_width(self, output, width):
        for line in output.splitlines():
            self.assertLessEqual(display_width(line), width, repr(line))

    def test_help_and_version(self):
        self.assertIn("Usage: mdview", self.rendered("", "--help"))
        self.assertIn("less -R", self.rendered("", "-h"))
        self.assertIn("mdview 0.1.0", self.rendered("", "--version"))

    def test_invalid_arguments(self):
        for args in [("--width",), ("--width", "0"), ("--width", "-1"),
                     ("--width", "10001"), ("--width", "9x"), ("--width", " 8"),
                     ("--width", "99999999999999999999"), ("--width=",),
                     ("--color", "yes"), ("--color",), ("--unknown",),
                     ("one.md", "two.md")]:
            with self.subTest(args=args):
                process = run("", *args)
                self.assertEqual(process.returncode, 2)
                self.assertEqual(process.stdout, b"")
                self.assertIn(b"mdview:", process.stderr)

    def test_file_and_stdin(self):
        source = "# Example\n\nSome **words**.\n"
        expected = self.rendered(source)
        self.assertEqual(self.rendered(source, "-"), expected)
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory) / "test.md"
            path.write_text(source)
            self.assertEqual(self.rendered("", str(path)), expected)
            process = run("", str(path) + ".missing")
            self.assertEqual(process.returncode, 1)
            self.assertIn(b"cannot open", process.stderr)
            self.assertEqual(process.stdout, b"")

    def test_end_of_options(self):
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory) / "--plain"
            path.write_text("content")
            process = subprocess.run([BIN, "--", "--plain"], cwd=directory,
                                     capture_output=True, timeout=10)
            self.assertEqual(process.returncode, 0)
            self.assertEqual(process.stdout, b"content\n")

    def test_empty_bom_and_crlf(self):
        self.assertEqual(self.rendered(""), "")
        self.assertEqual(self.rendered(b"\xef\xbb\xbf# Hi\r\n\r\nA\r\n", "--width=10"),
                         "==========\nHi\n==========\n\nA\n")

    def test_color_controls(self):
        source = "# Heading\n\n**bold** *emphasis* `code` ~~gone~~\n"
        self.assertNotIn("\x1b", self.rendered(source))
        colored = self.rendered(source, "--color", "always")
        for sequence in ("\x1b[1m", "\x1b[3m", "\x1b[36m", "\x1b[9m"):
            self.assertIn(sequence, colored)
        for args in [("--color=never",), ("--plain", "--color=always"),
                     ("--color=always", "--plain")]:
            self.assertNotIn("\x1b", self.rendered(source, *args))
        self.assertNotIn("\x1b", self.rendered(source, env={"NO_COLOR": "1"}))
        self.assertIn("\x1b", self.rendered(source, "--color=always", env={"NO_COLOR": "1"}))
        self.assertEqual(ANSI.sub("", colored), self.rendered(source, "--plain"))

    def test_wrapping_and_long_tokens(self):
        source = "alpha beta gamma delta epsilon " + "0123456789" * 9
        output = self.rendered(source, "--width=14")
        self.check_width(output, 14)
        self.assertEqual("".join(output.split()), "".join(source.split()))
        self.assertEqual(self.rendered("one two three", "--width", "7"), "one two\nthree\n")

    def test_hard_and_soft_breaks(self):
        self.assertEqual(self.rendered("one\ntwo  \nthree\\\nfour"), "one two\nthree\nfour\n")

    def test_unicode_wrapping(self):
        source = "界" * 20 + " cafe\u0301 " + "🙂" * 7
        for width in [2, 3, 5, 11, 24]:
            with self.subTest(width=width):
                output = self.rendered(source, "--width", str(width))
                self.check_width(output, width)
                self.assertEqual("".join(output.split()), "".join(source.split()))
                self.assertNotRegex(output, r"\n[\u0300-\u036f]")
        self.assertEqual(self.rendered("abc", "--width=1"), "a\nb\nc\n")

    def test_entities_links_and_images(self):
        source = ("&amp; &copy; &#169; &#x754c; &NotEqualTilde; &madeup; "
                  "[guide](https://example.org/?a=1&amp;b=2) "
                  "<https://example.org> ![alt](picture.png)")
        output = self.rendered(source, "--width=200")
        self.assertIn("& © © 界 ≂̸ &madeup;", output)
        self.assertIn("guide (https://example.org/?a=1&b=2)", output)
        self.assertEqual(output.count("https://example.org>"), 0)
        self.assertIn("[image: alt] (picture.png)", output)
        self.assertEqual(self.rendered("<https://example.org>"), "https://example.org\n")
        self.assertIn("guide (https://example.org)", self.rendered(
            "[guide][ref]\n\n[ref]: https://example.org \"title\""))

    def test_nested_lists_quotes_and_tasks(self):
        source = ("3. one two three four five six\n4. second\n   - nested\n"
                  "   - [x] task\n\n> quote words words words\n>\n> other\n")
        output = self.rendered(source, "--width=20")
        self.check_width(output, 20)
        self.assertIn("  3. one two three", output)
        self.assertIn("     four five six", output)
        self.assertIn("  4. second\n       • nested\n       • [x] task", output)
        self.assertIn("> quote words words\n> words\n> \n> other", output)

    def test_code_preserves_contents(self):
        code = "  x  =  1\n\tlong line " + "x" * 70 + "\n\nlast\n"
        output = self.rendered("```c\n" + code + "```\n", "--width=12")
        self.assertEqual(output, "    " + code.replace("\t", "    ").replace("\n", "\n    ")[:-4])
        self.assertGreater(max(map(display_width, output.splitlines())), 12)
        self.assertEqual(self.rendered("    indented\n        more\n"), "    indented\n        more\n")
        inline = self.rendered("`a\tb`", "--width=10")
        self.assertNotIn("\t", inline)

    def test_terminal_controls_and_invalid_utf8(self):
        malicious = b"safe\x1b[31mX\x07\x08\x00\xc2\x9b31m\xff" + "\u202eevil".encode()
        output = self.rendered(malicious)
        self.assertNotIn("\x1b", output)
        self.assertIn("safe�[31mX", output)
        self.assertIn("�evil", output)
        self.assertTrue(all(ord(c) >= 32 or c == "\n" for c in output))
        self.assertNotIn("\x1b", self.rendered("&#27;[2J &NewLine; &#x9b;31m"))
        self.assertNotIn("\x1b", self.rendered(b"```\n\x1b[2J\tcode\n```"))

    def test_table_alignment(self):
        source = "| Left | Center | Right |\n| :--- | :---: | ---: |\n| x | x | x |\n"
        output = self.rendered(source, "--width=80")
        self.assertIn("| x    |   x    |     x |", output)
        self.assertIn("+======+========+=======+", output)

    def test_table_empty_and_escaped_cells(self):
        output = self.rendered("| A | B |\n| --- | --- |\n| a\\|b | |\n| | last |")
        self.assertIn("a|b", output)
        self.assertIn("last", output)
        grid_lines = [line for line in output.splitlines() if line]
        self.assertEqual(len({display_width(line) for line in grid_lines}), 1)

    def test_table_wrapping_preserves_tokens(self):
        token = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
        source = "| A | B |\n| --- | --- |\n| " + token + " | second |\n"
        for width in [16, 24, 50]:
            output = self.rendered(source, "--width", str(width))
            self.check_width(output, width)
            borders = [i for i, char in enumerate(output.splitlines()[0]) if char == "+"]
            parts = [line[borders[0] + 1:borders[1]].strip()
                     for line in output.splitlines() if line.startswith("|")]
            self.assertEqual("".join(parts[1:]), token)

    def test_table_unicode_and_styles(self):
        source = "| 名 | Value |\n| --- | ---: |\n| **界界界界** | café |\n| 漢字 | `x` |\n"
        for width in [14, 20, 40]:
            output = self.rendered(source, "--width", str(width), "--color=always")
            self.check_width(output, width)
            self.assertIn("\x1b[1m", output)
            self.assertIn("\x1b[36m", output)
            lines = ANSI.sub("", output).splitlines()
            self.assertEqual(len({display_width(line) for line in lines}), 1)
            self.assertEqual(ANSI.sub("", output).count("界"), 4)

    def test_table_stacked(self):
        source = "| Name | Value | Empty |\n| --- | --- | --- |\n| Alice | 123456789012345 | |"
        output = self.rendered(source, "--width=10")
        self.check_width(output, 10)
        self.assertNotIn("+", output)
        self.assertIn("[row 1]", output)
        self.assertIn("Name:", output)
        self.assertIn("Alice", output)
        self.assertIn("123456789012345", "".join(output.split()))
        self.assertIn("Empty:", output)

    def test_table_inside_quote(self):
        source = "> | A | B |\n> | --- | --- |\n> | longlonglonglong | 界界 |\n"
        for width in [12, 24, 40]:
            output = self.rendered(source, "--width", str(width))
            self.check_width(output, width)
            self.assertTrue(all(line.startswith("> ") for line in output.splitlines()))

    def test_deep_nesting(self):
        output = self.rendered("> " * 100 + "payload", "--width=8")
        self.check_width(output, 8)
        self.assertEqual("".join(output.replace(">", "").split()), "payload")

    @unittest.skipIf(os.name == "nt", "POSIX pty check")
    def test_terminal_width_and_auto_color(self):
        import fcntl
        import pty
        import struct
        import termios
        master, slave = pty.openpty()
        try:
            fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 28, 0, 0))
            env = os.environ.copy()
            env.pop("NO_COLOR", None)
            env["TERM"] = "xterm-256color"
            process = subprocess.Popen([BIN], stdin=subprocess.PIPE, stdout=slave,
                                       stderr=subprocess.PIPE, env=env)
            _, errors = process.communicate(("# Heading\n\n" + "x" * 170).encode(), timeout=10)
            os.close(slave)
            slave = None
            chunks = []
            while True:
                try:
                    chunk = os.read(master, 4096)
                    if not chunk:
                        break
                    chunks.append(chunk)
                except OSError as error:
                    if error.errno != errno.EIO:
                        raise
                    break
            output = b"".join(chunks).decode().replace("\r\n", "\n")
            self.assertEqual(process.returncode, 0, errors)
            self.assertEqual("\x1b" in output, not PORTABLE)
            self.check_width(output, 80 if PORTABLE else 28)
            self.assertIn("x" * (80 if PORTABLE else 28) + "\n", output)
        finally:
            os.close(master)
            if slave is not None:
                os.close(slave)

    @unittest.skipIf(os.name == "nt" or PORTABLE, "POSIX SIGPIPE adapter check")
    def test_closed_pipe(self):
        for args in [[], ["--help"], ["--version"]]:
            with self.subTest(args=args):
                read_fd, write_fd = os.pipe()
                os.close(read_fd)
                try:
                    process = subprocess.Popen([BIN, *args], stdin=subprocess.PIPE,
                                               stdout=write_fd, stderr=subprocess.PIPE)
                    source = b"" if args else b"words words words\n\n" * 10000
                    _, errors = process.communicate(source, timeout=10)
                    self.assertEqual(process.returncode, 0, errors)
                    self.assertEqual(errors, b"")
                finally:
                    os.close(write_fd)

    @unittest.skipUnless(pathlib.Path("/dev/full").exists(), "requires /dev/full")
    def test_output_failure(self):
        for args in [[], ["--help"], ["--version"]]:
            with self.subTest(args=args), open("/dev/full", "wb", buffering=0) as full:
                process = subprocess.run([BIN, *args], input=b"content", stdout=full,
                                         stderr=subprocess.PIPE, timeout=10)
                self.assertEqual(process.returncode, 1)
                self.assertIn(b"cannot write output", process.stderr)

    @unittest.skipUnless(sys.platform == "linux" and platform.libc_ver()[0] == "glibc",
                         "requires glibc's fopencookie")
    def test_partial_read_failure(self):
        compiler = shlex.split(os.environ.get("CC", "cc"))
        if not compiler or not shutil.which(compiler[0]):
            self.skipTest("requires a C compiler for the fault-injection fixture")
        root = pathlib.Path(__file__).resolve().parent.parent
        sources = ["tests/partial_read.c", "src/input.c", "src/output.c", "src/text.c",
                   "vendor/md4c/entity.c"]
        with tempfile.TemporaryDirectory() as directory:
            executable = pathlib.Path(directory) / "partial-read"
            build = subprocess.run([*compiler, "-std=c99", "-D_GNU_SOURCE", "-Isrc", "-Ivendor/md4c",
                                    *sources, "-o", str(executable)], cwd=root,
                                   capture_output=True, timeout=30)
            self.assertEqual(build.returncode, 0, build.stderr.decode())
            process = subprocess.run([str(executable)], capture_output=True, timeout=10)
            self.assertEqual(process.returncode, 0, process.stderr)
            self.assertEqual(process.stdout, b"")
            self.assertIn(b"cannot read input", process.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
