# International hosts and URI references

These Ziran extensions to `urllib.parse` accept text. Python's `urljoin` retains
its existing compatibility rules.

- `idna_ascii(host)` and `idna_unicode(host)` convert complete DNS names with
  Unicode 15.1 nontransitional UTS #46 mapping, NFC, STD3, hyphen, Bidi and
  ContextJ checks. Both enforce DNS length limits, preserve a trailing root dot
  and raise `ValueError` for invalid input. Neither returns partial labels.
- `uri_valid(url)` checks RFC 3986 URI syntax including a required scheme.
- `url_valid(url)` checks HTTP(S) URLs with a DNS name or IPv6 literal and a
  port in range. Unicode is allowed in DNS names. Encode non-ASCII path and
  query bytes as percent escapes. This checks syntax only and performs no DNS
  lookup or browser URL repair.
- `uri_resolve(base, reference)` implements strict RFC 3986 section 5, including
  empty delimiters. Invalid input raises `ValueError`.

The C99 headers reuse `text/uri.h` for component boundaries and
`text/ziran_text.h` for UTF-8. IDNA uses the Unicode mapping data and RFC 3492
algorithm directly so the portable image needs no host ICU or libidn2 library.
`generate_idna.py` regenerates `idna_data.h` from Unicode 15.1 data with Python
3.13 and the matching UCD `DerivedJoiningType.txt`. The Unicode license is
embedded in the generated header. Runtime conversion needs no Python or data files.
