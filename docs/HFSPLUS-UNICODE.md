# HFS+ Unicode name comparison

QBoot uses fixed, versioned HFS+ name rules, not host Unicode normalization or locale-dependent case conversion.

## Implemented rules

- Strict UTF-8 decoding to UTF-16.
- Recursive Unicode 3.2 canonical decomposition and canonical combining-class ordering.
- Algorithmic Hangul decomposition into conjoining Jamo.
- HFS+ exclusions U+2000–U+2FFF and U+F900–U+FAFF remain unchanged; supplementary scalars remain surrogate pairs.
- HFS+ and HFSX 0xCF use Apple's TN1150 FastUnicodeCompare mapping. Zero mappings are ignored; U+0000 maps to a non-zero sentinel.
- HFSX binary mode 0xBC compares normalized UTF-16 code units without folding or ignorables.
- Catalog keys are rejected if UTF-16 is malformed or not HFS+ normalized.

The current catalog path lookup scans leaf records; it does not use the full TN1150 ordering for B-tree index traversal. Real Apple volume interoperability remains untested.

## Data provenance and licensing

UnicodeData-3.2.0.trimmed.txt contains required canonical decomposition and combining-class records from the Unicode Character Database. Its Unicode License V3 is reproduced in NOTICE-UNICODE.

tn1150_lower_case.txt contains the 2,816 16-bit gLowerCaseTable values used by TN1150 FastUnicodeCompare. The generated table is checked against a SHA-256 digest of big-endian values. No Apple function body is copied. The TN1150 page links the FastUnicodeCompare.c sample download but does not state separate downloadable-sample license terms; the mapping data therefore remains subject to a release/legal review.

Regenerate and verify with python3 tools/gen_hfsplus_unicode.py and python3 tools/gen_hfsplus_unicode.py --check.