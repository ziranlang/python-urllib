#ifndef ZIRAN_IDNA_H
#define ZIRAN_IDNA_H
#include "../text/ziran_text.h"
#include <string.h>

typedef struct {
  unsigned start, offset;
  unsigned char count, valid, ignored, ccc, mark, bidi, join;
} IdnaProperty;

typedef struct {
  unsigned a, b, result;
} IdnaPair;

#include "idna_data.h"

static const IdnaProperty *idna_prop(unsigned c) {
  size_t lo = 0, hi = sizeof(idna_properties) / sizeof(*idna_properties);
  while (lo + 1 < hi) {
    size_t mid = (lo + hi) / 2;
    if (idna_properties[mid].start <= c) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  return idna_properties + lo;
}

static unsigned idna_compose(unsigned a, unsigned b) {
  if (a >= 0x1100 && a < 0x1113 && b >= 0x1161 && b < 0x1176) {
    return 0xac00 + ((a - 0x1100) * 21 + b - 0x1161) * 28;
  }
  if (a >= 0xac00 && a <= 0xd7a3 && (a - 0xac00) % 28 == 0 && b > 0x11a7 &&
      b < 0x11c3) {
    return a + b - 0x11a7;
  }
  size_t lo = 0, hi = sizeof(idna_pairs) / sizeof(*idna_pairs);
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    const IdnaPair *p = idna_pairs + mid;
    if (p->a == a && p->b == b) {
      return p->result;
    }
    if (p->a < a || (p->a == a && p->b < b)) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return 0;
}

/* At most four canonical decomposition scalars per DNS label character. */
static size_t idna_nfc(unsigned *s, size_t n) {
  for (size_t i = 1; i < n; i++) {
    unsigned c = s[i], cc = idna_prop(c)->ccc;
    size_t j = i;
    while (cc && j && idna_prop(s[j - 1])->ccc > cc) {
      s[j] = s[j - 1];
      j--;
    }
    s[j] = c;
  }
  size_t starter = 0, w = 0;
  unsigned last = 0;
  for (size_t i = 0; i < n; i++) {
    unsigned cc = idna_prop(s[i])->ccc;
    unsigned v = w && (!last || last < cc) ? idna_compose(s[starter], s[i]) : 0;
    if (v) {
      s[starter] = v;
    } else {
      if (!cc) {
        starter = w;
      }
      s[w++] = s[i];
      last = cc;
    }
  }
  return w;
}

/* RFC 3492. DNS lengths bound the encoder delta. Guard the decoder before
 * multiplication, including for noncanonical, oversized integers. */
static unsigned idna_bias(unsigned delta, unsigned count, int first) {
  delta /= first ? 700 : 2;
  delta += delta / count;
  unsigned k = 0;
  while (delta > 455) {
    delta /= 35;
    k += 36;
  }
  return k + 36 * delta / (delta + 38);
}

static unsigned idna_threshold(unsigned k, unsigned bias) {
  return k <= bias ? 1 : k >= bias + 26 ? 26 : k - bias;
}

static const char idna_digits[] = "abcdefghijklmnopqrstuvwxyz0123456789";

static size_t idna_encode(const unsigned *s, size_t len, char *out) {
  size_t w = 0;
  unsigned basic = 0;
  for (size_t j = 0; j < len; j++) {
    if (s[j] < 128) {
      out[w++] = (char)s[j];
      basic++;
    }
  }
  if (basic == len) {
    return w;
  }
  if (w > 58) {
    return 0;
  }
  memmove(out + 4, out, w);
  memcpy(out, "xn--", 4);
  w += 4;
  if (basic) {
    out[w++] = '-';
  }
  unsigned n = 128, delta = 0, bias = 72, h = basic;
  while (h < len) {
    unsigned m = 0x110000;
    for (size_t j = 0; j < len; j++) {
      if (s[j] >= n && s[j] < m) {
        m = s[j];
      }
    }
    delta += (m - n) * (h + 1);
    n = m;
    for (size_t j = 0; j < len; j++) {
      if (s[j] < n) {
        delta++;
      }
      if (s[j] != n) {
        continue;
      }
      unsigned q = delta;
      for (unsigned k = 36;; k += 36) {
        unsigned t = idna_threshold(k, bias);
        if (w >= 63) {
          return 0;
        }
        if (q < t) {
          out[w++] = idna_digits[q];
          break;
        }
        out[w++] = idna_digits[t + (q - t) % (36 - t)];
        q = (q - t) / (36 - t);
      }
      bias = idna_bias(delta, h + 1, h == basic);
      delta = 0;
      h++;
    }
    delta++;
    n++;
  }
  return w;
}

static size_t idna_decode(const char *in, size_t len, unsigned *s) {
  unsigned count = 0, n = 128, i = 0, bias = 72;
  size_t pos = 4;
  for (size_t j = 4; j < len; j++) {
    if (in[j] == '-') {
      pos = j + 1;
    }
  }
  if (pos == 5 || pos == len) {
    return 0;
  }
  for (size_t j = 4; j + 1 < pos; j++) {
    s[count++] = (unsigned char)in[j];
  }
  while (pos < len) {
    unsigned old = i, weight = 1;
    for (unsigned k = 36;; k += 36) {
      if (pos == len) {
        return 0;
      }
      const char *p = strchr(idna_digits, in[pos++]);
      if (!p) {
        return 0;
      }
      unsigned digit = (unsigned)(p - idna_digits), t = idna_threshold(k, bias);
      if (digit > (0x4400000 - i) / weight) {
        return 0;
      }
      i += digit * weight;
      if (digit < t) {
        break;
      }
      if (weight > 0x4400000 / (36 - t)) {
        return 0;
      }
      weight *= 36 - t;
    }
    count++;
    bias = idna_bias(i - old, count, old == 0);
    n += i / count;
    if (n > 0x10ffff) {
      return 0;
    }
    i %= count;
    memmove(s + i + 1, s + i, (count - i - 1) * sizeof(*s));
    s[i++] = n;
  }
  return count;
}

static int idna_joiner(const unsigned *s, size_t n, size_t i) {
  if (i && idna_prop(s[i - 1])->ccc == 9) {
    return 1;
  }
  if (s[i] == 0x200d) {
    return 0;
  }
  size_t l = i, r = i + 1;
  while (l && idna_prop(s[l - 1])->join == 'T') {
    l--;
  }
  while (r < n && idna_prop(s[r])->join == 'T') {
    r++;
  }
  return l && r < n && strchr("LD", idna_prop(s[l - 1])->join) &&
         strchr("RD", idna_prop(s[r])->join);
}

/* RFC 5893 applies to every label once any label has R, AL or AN. */
static int idna_label(unsigned *s, size_t n, int *bidi, int *bad) {
  if (!n || n > 63 || s[0] == '-' || s[n - 1] == '-' ||
      (n >= 4 && s[2] == '-' && s[3] == '-') || idna_prop(s[0])->mark) {
    return 0;
  }

  enum { Left, Right, Arabic, AN, EN, NSM };

  unsigned first = idna_prop(s[0])->bidi, last = first, seen = 0;
  int rtl = first == Right || first == Arabic;
  if (!rtl && first != Left) {
    *bad = 1;
  }
  for (size_t i = 0; i < n; i++) {
    const IdnaProperty *p = idna_prop(s[i]);
    if (!p->valid || s[i] == '.' ||
        ((s[i] == 0x200c || s[i] == 0x200d) && !idna_joiner(s, n, i))) {
      return 0;
    }
    unsigned b = p->bidi;
    seen |= 1u << b;
    if (b != NSM) {
      last = b;
    }
    if (b >= Right && b <= AN) {
      *bidi = 1;
      if (!rtl) {
        *bad = 1;
      }
    }
    if ((rtl && b == Left) || b > 10) {
      *bad = 1;
    }
  }
  if ((seen & (1 << EN)) && (seen & (1 << AN))) {
    *bad = 1;
  }
  if (last > EN) {
    *bad = 1;
  }
  return 1;
}

static size_t idna_finish(unsigned *s, size_t n, char *ascii, int *bidi, int *bad) {
  n = idna_nfc(s, n);
  if (n > 63) {
    return 0;
  }
  if (n >= 4 && s[0] == 'x' && s[1] == 'n' && s[2] == '-' && s[3] == '-') {
    char original[63];
    for (size_t i = 0; i < n; i++) {
      if (s[i] >= 128) {
        return 0;
      }
      original[i] = (char)s[i];
    }
    size_t decoded = idna_decode(original, n, s);
    if (!idna_label(s, decoded, bidi, bad)) {
      return 0;
    }
    unsigned norm[252];
    size_t w = 0;
    for (size_t i = 0; i < decoded; i++) {
      const IdnaProperty *p = idna_prop(s[i]);
      if (p->count) {
        for (unsigned j = 0; j < p->count; j++) {
          norm[w++] = idna_mapping[p->offset + j];
        }
      } else {
        norm[w++] = s[i];
      }
    }
    if (idna_nfc(norm, w) != decoded || memcmp(norm, s, decoded * sizeof(*s)) ||
        idna_encode(s, decoded, ascii) != n || memcmp(ascii, original, n)) {
      return 0;
    }
    return decoded;
  }
  return idna_label(s, n, bidi, bad) ? n : 0;
}

/* Strict nontransitional UTS #46. Return byte count or zero on error.
 * A final DNS root dot is preserved. Output is only usable on success. */
static inline size_t ziran_idna(const char *input, size_t len, int unicode, char *out,
                                size_t capacity) {
  if (!input || !out) {
    return 0;
  }
  unsigned s[252];
  size_t at = 0, n = 0, w = 0, dns = 0;
  int bidi = 0, bad = 0;
  while (at < len || n) {
    unsigned c = '.';
    int end = at == len;
    if (!end &&
        zx_text_utf8_next((const unsigned char *)input, len, &at, &c) != ZX_TEXT_OK) {
      return 0;
    }
    const IdnaProperty *p = idna_prop(c);
    if (p->ignored) {
      continue;
    }
    /* Defer STD3 rejection of <, = and > until NFC can compose U+0338. */
    if (!p->valid && !p->count && c != '<' && c != '=' && c != '>') {
      return 0;
    }
    for (unsigned j = 0; j < (p->count ? p->count : 1); j++) {
      unsigned value = p->count ? idna_mapping[p->offset + j] : c;
      if (value != '.') {
        if (n == 252) {
          return 0;
        }
        s[n++] = value;
        continue;
      }
      char ascii[63];
      n = idna_finish(s, n, ascii, &bidi, &bad);
      if (!n) {
        return 0;
      }
      size_t bytes = idna_encode(s, n, ascii);
      if (!bytes || dns + bytes > 253) {
        return 0;
      }
      dns += bytes;
      if (unicode) {
        for (size_t k = 0; k < n; k++) {
          if (zx_text_utf8_put(s[k], out, capacity, &w) != ZX_TEXT_OK) {
            return 0;
          }
        }
      } else {
        if (bytes > capacity - w) {
          return 0;
        }
        memcpy(out + w, ascii, bytes);
        w += bytes;
      }
      if (!end) {
        if (w >= capacity) {
          return 0;
        }
        out[w++] = '.';
        dns++;
      }
      n = 0;
    }
  }
  if (!w || w >= capacity || (bidi && bad)) {
    return 0;
  }
  out[w] = 0;
  return w;
}
#endif
