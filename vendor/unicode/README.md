# Unicode display widths

`src/widths.h` bundles interval tables derived from Unicode 17.0.0:

- https://www.unicode.org/Public/17.0.0/ucd/UnicodeData.txt
- https://www.unicode.org/Public/17.0.0/ucd/EastAsianWidth.txt

The Unicode data license is included in `LICENSE.txt`.
No locale, `wcwidth`, Python, or network access is needed to build or run.

Nonspacing marks, enclosing marks, format characters, and Hangul medial/final
jamo have width zero. East Asian wide and fullwidth characters have width two;
other characters have width one. Soft hyphen has width one. Input terminal
controls and bidi overrides are sanitized separately before layout.
Ambiguous-width characters use one column. Emoji grapheme clusters are not
combined.

To regenerate the tables, download those two files and run, from the repo root:

```sh
python3 tools/gen_widths.py /path/UnicodeData.txt /path/EastAsianWidth.txt
```

Input SHA-256:

```text
2e1efc1dcb59c575eedf5ccae60f95229f706ee6d031835247d843c11d96470c  UnicodeData.txt
ea7ce50f3444a050333448dffef1cadd9325af55cbb764b4a2280faf52170a33  EastAsianWidth.txt
```
