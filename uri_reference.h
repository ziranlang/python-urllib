#ifndef ZIRAN_URI_REFERENCE_H
#define ZIRAN_URI_REFERENCE_H
#include "../text/uri.h"
#include "idna.h"

static int uri_digit(char c) {
  return c >= '0' && c <= '9';
}

static int uri_hex(char c) {
  return uri_digit(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}

static int uri_chars(const char *s, size_t n, const char *extra, int escapes) {
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c == '%' && escapes && n - i >= 3 && uri_hex(s[i + 1]) && uri_hex(s[i + 2])) {
      i += 2;
      continue;
    }
    if (!ziran_uri_alpha(c) && !uri_digit(c) && !strchr("-._~!$&'()*+,;=", c) &&
        !strchr(extra, c)) {
      return 0;
    }
  }
  return 1;
}

/* Match RFC 3986 IP-literal grammar, counting a final IPv4address as two h16s. */
static int uri_literal(const char *s, size_t n, int web) {
  size_t i = 0;
  int compressed = 0, words = 0;
  if (!web && n && (s[0] == 'v' || s[0] == 'V')) {
    i = 1;
    while (i < n && uri_hex(s[i])) {
      i++;
    }
    return i > 1 && i + 1 < n && s[i] == '.' && uri_chars(s + i + 1, n - i - 1, ":", 0);
  }
  if (n >= 2 && s[0] == ':' && s[1] == ':') {
    i = 2;
    compressed = 1;
  }
  while (i < n) {
    size_t start = i;
    while (i < n && uri_hex(s[i])) {
      i++;
    }
    if (i == start || i - start > 4) {
      return 0;
    }
    if (i < n && s[i] == '.') {
      i = start;
      for (int k = 0; k < 4; k++) {
        unsigned v = 0;
        start = i;
        while (i < n && uri_digit(s[i])) {
          v = v * 10 + s[i++] - '0';
          if (v > 255) {
            return 0;
          }
        }
        if (i == start || (i - start > 1 && s[start] == '0') ||
            (k < 3 && (i == n || s[i++] != '.'))) {
          return 0;
        }
      }
      if (i != n) {
        return 0;
      }
      words += 2;
      break;
    }
    if (++words > 8) {
      return 0;
    }
    if (i < n) {
      if (s[i++] != ':' || i == n) {
        return 0;
      }
      if (s[i] == ':') {
        if (compressed) {
          return 0;
        }
        compressed = 1;
        i++;
      }
    }
  }
  return compressed ? words < 8 : words == 8;
}

static int uri_authority(const char *s, size_t n, int web) {
  const char *at = memchr(s, '@', n);
  if (at) {
    if (!uri_chars(s, at - s, ":", 1)) {
      return 0;
    }
    n -= at + 1 - s;
    s = at + 1;
  }
  size_t i = 0;
  if (n && s[0] == '[') {
    const char *end = memchr(s, ']', n);
    if (!end || !uri_literal(s + 1, end - s - 1, web)) {
      return 0;
    }
    i = end - s + 1;
  } else {
    while (i < n && s[i] != ':') {
      i++;
    }
    if (web) {
      char host[255];
      if (!ziran_idna(s, i, 0, host, sizeof host)) {
        return 0;
      }
    } else if (!uri_chars(s, i, "", 1)) {
      return 0;
    }
  }
  if (i == n) {
    return 1;
  }
  if (s[i++] != ':') {
    return 0;
  }
  unsigned port = 0;
  for (; i < n; i++) {
    if (!uri_digit(s[i])) {
      return 0;
    }
    if (web) {
      port = port * 10 + s[i] - '0';
      if (port > 65535) {
        return 0;
      }
    }
  }
  return 1;
}

static int uri_parse_reference(const char *s, ZiranUri *u, int web) {
  ziran_uri_split(s, strlen(s), 1, u);
  if (web) {
    if (!u->authority || (u->scheme_len != 4 && u->scheme_len != 5)) {
      return 0;
    }
    for (size_t i = 0; i < u->scheme_len; i++) {
      if (zx_text_fold_ascii(s[i]) != "https"[i]) {
        return 0;
      }
    }
  }
  if (u->authority && !uri_authority(s + u->authority, u->authority_len, web)) {
    return 0;
  }
  if (!u->scheme_len && !u->authority) {
    for (size_t j = 0; j < u->path_len && s[j] != '/'; j++) {
      if (s[j] == ':') {
        return 0;
      }
    }
  }
  return uri_chars(s + u->path, u->path_len, ":@/", 1) &&
         uri_chars(s + u->query, u->query_len, ":@/?", 1) &&
         uri_chars(s + u->fragment, u->fragment_len, ":@/?", 1);
}

/* Section 5.2.4 operates on literal segments, never decoded octets. */
static size_t uri_remove_dots(char *s, size_t n) {
  size_t i = 0, w = 0;
  while (i < n) {
    size_t left = n - i;
    if (s[i] == '.' && (left == 1 || s[i + 1] == '/')) {
      i += left == 1 ? 1 : 2;
      continue;
    }
    if (left >= 2 && !memcmp(s + i, "..", 2) && (left == 2 || s[i + 2] == '/')) {
      i += left == 2 ? 2 : 3;
      continue;
    }
    if (left >= 2 && !memcmp(s + i, "/.", 2) && (left == 2 || s[i + 2] == '/')) {
      i += 2;
      if (i == n) {
        s[w++] = '/';
      }
      continue;
    }
    if (left >= 3 && !memcmp(s + i, "/..", 3) && (left == 3 || s[i + 3] == '/')) {
      i += 3;
      while (w && s[w - 1] != '/') {
        w--;
      }
      if (w) {
        w--;
      }
      if (i == n) {
        s[w++] = '/';
      }
      continue;
    }
    s[w++] = s[i++];
    while (i < n && s[i] != '/') {
      s[w++] = s[i++];
    }
  }
  return w;
}

/* Strict section 5.2 resolution. Caller frees the result. */
static inline char *ziran_uri_resolve(const char *base, const char *ref) {
  ZiranUri b, r;
  if (!uri_parse_reference(base, &b, 0) || !b.scheme_len ||
      !uri_parse_reference(ref, &r, 0)) {
    return NULL;
  }
  size_t bn = strlen(base), rn = strlen(ref);
  if (rn > SIZE_MAX - 3 || bn > SIZE_MAX - rn - 3) {
    return NULL;
  }
  char *out = malloc(bn + rn + 3);
  if (!out) {
    return NULL;
  }
  size_t w = 0;
  int inherit = !r.scheme_len && !r.authority;
  if (!r.scheme_len) {
    w = inherit ? b.path : b.scheme_len + 1;
    memcpy(out, base, w);
  }
  memcpy(out + w, ref, r.path);
  w += r.path;
  if (inherit && !r.path_len) {
    size_t take = b.path_len;
    if (!r.query && b.query) {
      take += 1 + b.query_len;
    }
    memcpy(out + w, base + b.path, take);
    w += take;
  } else {
    size_t start = w;
    if (inherit && ref[r.path] != '/') {
      size_t prefix = b.path_len;
      while (prefix && base[b.path + prefix - 1] != '/') {
        prefix--;
      }
      memcpy(out + w, base + b.path, prefix);
      w += prefix;
      if (b.authority && !b.path_len) {
        out[w++] = '/';
      }
    }
    memcpy(out + w, ref + r.path, r.path_len);
    w = start + uri_remove_dots(out + start, w - start + r.path_len);
  }
  strcpy(out + w, ref + r.path + r.path_len);
  return out;
}
#endif
