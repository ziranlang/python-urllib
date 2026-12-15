#include "py_common.h"

static int is_unreserved(unsigned char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
         c == '-' || c == '.' || c == '_' || c == '~';
}

static char *percent_encode(const char *s, size_t len, const char *safe, int plus) {
  static const char *hex = "0123456789ABCDEF";
  char *out = (char *)malloc(len * 3 + 1);
  size_t pos = 0;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)s[i];
    if (plus && c == ' ') {
      out[pos++] = '+';
    } else if (is_unreserved(c) || (safe && strchr(safe, (char)c))) {
      out[pos++] = (char)c;
    } else {
      out[pos++] = '%';
      out[pos++] = hex[c >> 4];
      out[pos++] = hex[c & 0xf];
    }
  }
  out[pos] = 0;
  return out;
}

static int hex_val(unsigned char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  return -1;
}

static char *percent_decode(const char *s, size_t len, int plus, size_t *out_len) {
  char *out = (char *)malloc(len + 1);
  size_t pos = 0;
  for (size_t i = 0; i < len; i++) {
    if (plus && s[i] == '+') {
      out[pos++] = ' ';
    } else if (s[i] == '%' && i + 2 < len) {
      int hi = hex_val((unsigned char)s[i + 1]);
      int lo = hex_val((unsigned char)s[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out[pos++] = (char)((hi << 4) | lo);
        i += 2;
        continue;
      }
      out[pos++] = s[i];
    } else {
      out[pos++] = s[i];
    }
  }
  out[pos] = 0;
  if (out_len) {
    *out_len = pos;
  }
  return out;
}

static zx_value up_quote_impl(zx_value args, int plus) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = py_cstr(py_require_arg(args, n, 0, kw, "string"), &len);
  char *safe =
      py_cstr(py_arg(args, n, 1, kw, "safe", zxv_string(plus ? "" : "/")), NULL);
  char *enc = percent_encode(s, len, safe, plus);
  zx_value res = zxv_string(enc);
  free(s);
  free(safe);
  free(enc);
  return res;
}

static zx_value up_unquote_impl(zx_value args, int plus) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = py_cstr(py_require_arg(args, n, 0, kw, "string"), &len);
  size_t out_len = 0;
  char *dec = percent_decode(s, len, plus, &out_len);
  zx_value res = py_str_n(dec, out_len);
  free(s);
  free(dec);
  return res;
}

static zx_value up_quote(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_quote_impl(args, 0);
}

static zx_value up_quote_plus(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_quote_impl(args, 1);
}

static zx_value up_unquote(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_unquote_impl(args, 0);
}

static zx_value up_unquote_plus(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_unquote_impl(args, 1);
}

static zx_value up_parse_qsl(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *qs = py_cstr(py_require_arg(args, n, 0, kw, "qs"), &len);
  int keep_blank =
      zxv_truth(py_arg(args, n, 1, kw, "keep_blank_values", zxv_boolean(0)));
  zx_value out = zxv_array();
  size_t idx = 0, i = 0;
  while (i < len) {
    size_t start = i;
    while (i < len && qs[i] != '&' && qs[i] != ';') {
      i++;
    }
    size_t seg_len = i - start;
    if (i < len) {
      i++;
    }
    if (seg_len == 0) {
      continue;
    }
    const char *eq = (const char *)memchr(qs + start, '=', seg_len);
    if (!eq && !keep_blank) {
      continue;
    }
    size_t klen = eq ? (size_t)(eq - (qs + start)) : seg_len;
    size_t vlen = eq ? (seg_len - klen - 1) : 0;
    if (vlen == 0 && !keep_blank) {
      continue;
    }
    size_t dklen = 0, dvlen = 0;
    char *dk = percent_decode(qs + start, klen, 1, &dklen);
    char *dv = eq ? percent_decode(eq + 1, vlen, 1, &dvlen) : py_strdup("");
    zxv_set(out, zxv_number((double)idx++),
            py_tuple_from_array(zxv_list(py_str_n(dk, dklen), py_str_n(dv, dvlen))));
    free(dk);
    free(dv);
  }
  free(qs);
  return out;
}

static zx_value up_parse_qs(zx_value ctx, zx_value args) {
  zx_value pairs = up_parse_qsl(ctx, args);
  zx_value out = zxv_object();
  size_t len = (size_t)zxv_length(pairs);
  for (size_t i = 0; i < len; i++) {
    zx_value pair = zxv_get(pairs, zxv_number((double)i));
    zx_value k = zxv_get(pair, zxv_number(0));
    zx_value v = zxv_get(pair, zxv_number(1));
    zx_value bucket = zxv_get(out, k);
    if (py_absent(bucket)) {
      bucket = zxv_array();
      zxv_set(out, k, bucket);
    }
    zxv_set(bucket, zxv_number(zxv_length(bucket)), v);
  }
  return out;
}

static zx_value up_urlencode(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value q = py_require_arg(args, n, 0, kw, "query");
  int doseq = zxv_truth(py_arg(args, n, 1, kw, "doseq", zxv_boolean(0)));
  zx_value pairs = (py_is_map(q) || (!zxv_is_array(q) &&
                                     zxv_equal(zxv_typeof(q), zxv_string("object"))))
                       ? py_map_entries(q)
                       : py_to_array(q);
  zx_value parts = zxv_array();
  size_t plen = (size_t)zxv_length(pairs), oidx = 0;
  for (size_t i = 0; i < plen; i++) {
    zx_value pair = zxv_get(pairs, zxv_number((double)i));
    size_t klen = 0;
    char *k = py_cstr(zxv_get(pair, zxv_number(0)), &klen);
    char *ek = percent_encode(k, klen, "", 1);
    zx_value val = zxv_get(pair, zxv_number(1));
    if (doseq && zxv_is_array(val)) {
      size_t vcount = (size_t)zxv_length(val);
      for (size_t j = 0; j < vcount; j++) {
        size_t vlen = 0;
        char *vs = py_cstr(zxv_get(val, zxv_number((double)j)), &vlen);
        char *ev = percent_encode(vs, vlen, "", 1);
        zxv_set(
            parts, zxv_number((double)oidx++),
            zxv_concat(zxv_string(ek), zxv_concat(zxv_string("="), zxv_string(ev))));
        free(vs);
        free(ev);
      }
    } else {
      size_t vlen = 0;
      char *vs = py_cstr(val, &vlen);
      char *ev = percent_encode(vs, vlen, "", 1);
      zxv_set(parts, zxv_number((double)oidx++),
              zxv_concat(zxv_string(ek), zxv_concat(zxv_string("="), zxv_string(ev))));
      free(vs);
      free(ev);
    }
    free(k);
    free(ek);
  }
  return zxv_method1(parts, "join", zxv_string("&"));
}

static zx_value parse_url_parts(const char *s, size_t len, int has_params) {
  const char *p = s;
  const char *end = s + len;
  char *scheme = py_strdup("");
  const char *colon = (const char *)memchr(p, ':', (size_t)(end - p));
  if (colon && colon > p) {
    int ok = (p[0] >= 'a' && p[0] <= 'z') || (p[0] >= 'A' && p[0] <= 'Z');
    for (const char *c = p + 1; ok && c < colon; c++) {
      if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
            (*c >= '0' && *c <= '9') || *c == '+' || *c == '-' || *c == '.')) {
        ok = 0;
      }
    }
    if (ok) {
      free(scheme);
      scheme = (char *)malloc((size_t)(colon - p) + 1);
      for (size_t i = 0; i < (size_t)(colon - p); i++) {
        char ch = p[i];
        scheme[i] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch;
      }
      scheme[colon - p] = 0;
      p = colon + 1;
    }
  }
  const char *netloc = "";
  size_t netloc_len = 0;
  if (p + 1 < end && p[0] == '/' && p[1] == '/') {
    p += 2;
    netloc = p;
    while (p < end && *p != '/' && *p != '?' && *p != '#') {
      p++;
    }
    netloc_len = (size_t)(p - netloc);
  }
  const char *hash = (const char *)memchr(p, '#', (size_t)(end - p));
  const char *frag = hash ? hash + 1 : "";
  size_t frag_len = hash ? (size_t)(end - frag) : 0;
  const char *before_hash = hash ? hash : end;

  const char *qmark = (const char *)memchr(p, '?', (size_t)(before_hash - p));
  const char *query = qmark ? qmark + 1 : "";
  size_t query_len = qmark ? (size_t)(before_hash - query) : 0;
  const char *before_query = qmark ? qmark : before_hash;

  const char *semi =
      has_params ? (const char *)memchr(p, ';', (size_t)(before_query - p)) : NULL;
  const char *params = semi ? semi + 1 : "";
  size_t params_len = semi ? (size_t)(before_query - params) : 0;
  const char *path_end = semi ? semi : before_query;
  size_t path_len = (size_t)(path_end - p);

  zx_value tup = zxv_array();
  zxv_set(tup, zxv_number(0), zxv_string(scheme));
  zxv_set(tup, zxv_number(1), py_str_n(netloc, netloc_len));
  zxv_set(tup, zxv_number(2), py_str_n(p, path_len));
  if (has_params) {
    zxv_set(tup, zxv_number(3), py_str_n(params, params_len));
    zxv_set(tup, zxv_number(4), py_str_n(query, query_len));
    zxv_set(tup, zxv_number(5), py_str_n(frag, frag_len));
    zxv_set(tup, zxv_string("params"), py_str_n(params, params_len));
  } else {
    zxv_set(tup, zxv_number(3), py_str_n(query, query_len));
    zxv_set(tup, zxv_number(4), py_str_n(frag, frag_len));
  }
  zxv_set(tup, zxv_string("scheme"), zxv_string(scheme));
  zxv_set(tup, zxv_string("netloc"), py_str_n(netloc, netloc_len));
  zxv_set(tup, zxv_string("path"), py_str_n(p, path_len));
  zxv_set(tup, zxv_string("query"), py_str_n(query, query_len));
  zxv_set(tup, zxv_string("fragment"), py_str_n(frag, frag_len));
  free(scheme);
  return py_tuple_from_array(tup);
}

static zx_value up_urlparse(zx_value ctx, zx_value args) {
  (void)ctx;
  size_t len = 0;
  char *s = py_cstr(zxv_get(args, zxv_number(0)), &len);
  zx_value res = parse_url_parts(s, len, 1);
  free(s);
  return res;
}

static zx_value up_urlsplit(zx_value ctx, zx_value args) {
  (void)ctx;
  size_t len = 0;
  char *s = py_cstr(zxv_get(args, zxv_number(0)), &len);
  zx_value res = parse_url_parts(s, len, 0);
  free(s);
  return res;
}

static zx_value unparse_impl(zx_value parts, int has_params) {
  zx_value arr = py_to_array(parts);
  zx_value scheme = zxv_get(arr, zxv_number(0));
  zx_value netloc = zxv_get(arr, zxv_number(1));
  zx_value path = zxv_get(arr, zxv_number(2));
  zx_value params = has_params ? zxv_get(arr, zxv_number(3)) : __zxv_empty_string();
  zx_value query = zxv_get(arr, zxv_number(has_params ? 4 : 3));
  zx_value frag = zxv_get(arr, zxv_number(has_params ? 5 : 4));
  zx_value out = __zxv_empty_string();
  if (zxv_length(scheme) > 0) {
    out = zxv_concat(scheme, zxv_string(":"));
  }
  if (zxv_length(netloc) > 0) {
    out = zxv_concat(out, zxv_concat(zxv_string("//"), netloc));
  }
  out = zxv_concat(out, path);
  if (has_params && zxv_length(params) > 0) {
    out = zxv_concat(out, zxv_concat(zxv_string(";"), params));
  }
  if (zxv_length(query) > 0) {
    out = zxv_concat(out, zxv_concat(zxv_string("?"), query));
  }
  if (zxv_length(frag) > 0) {
    out = zxv_concat(out, zxv_concat(zxv_string("#"), frag));
  }
  return out;
}

static zx_value up_urlunparse(zx_value ctx, zx_value args) {
  (void)ctx;
  return unparse_impl(zxv_get(args, zxv_number(0)), 1);
}

static zx_value up_urlunsplit(zx_value ctx, zx_value args) {
  (void)ctx;
  return unparse_impl(zxv_get(args, zxv_number(0)), 0);
}

static char *normalize_url_path(const char *path) {
  size_t len = strlen(path);
  int leading = (len > 0 && path[0] == '/');
  int trailing = (len > 0 && path[len - 1] == '/') ||
                 (len >= 2 && strcmp(path + len - 2, "/.") == 0) ||
                 (len >= 3 && strcmp(path + len - 3, "/..") == 0) ||
                 strcmp(path, ".") == 0 || strcmp(path, "..") == 0;
  char *copy = py_strdup(path);
  const char **segs = (const char **)calloc(len + 1, sizeof(char *));
  size_t depth = 0;
  char *p = copy;
  while (*p) {
    while (*p == '/') {
      p++;
    }
    if (!*p) {
      break;
    }
    char *seg = p;
    while (*p && *p != '/') {
      p++;
    }
    if (*p == '/') {
      *p++ = 0;
    }
    if (strcmp(seg, ".") == 0) {
      continue;
    }
    if (strcmp(seg, "..") == 0) {
      if (depth > 0) {
        depth--;
      }
    } else {
      segs[depth++] = seg;
    }
  }
  char *out = (char *)malloc(len + 4);
  size_t pos = 0;
  if (leading) {
    out[pos++] = '/';
  }
  for (size_t i = 0; i < depth; i++) {
    if (i > 0) {
      out[pos++] = '/';
    }
    size_t sl = strlen(segs[i]);
    memcpy(out + pos, segs[i], sl);
    pos += sl;
  }
  if (trailing && (pos == 0 || out[pos - 1] != '/')) {
    out[pos++] = '/';
  }
  out[pos] = 0;
  free((void *)segs);
  free(copy);
  return out;
}

static zx_value up_urljoin(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value base_s = zxv_get(args, zxv_number(0));
  zx_value url_s = zxv_get(args, zxv_number(1));
  if (zxv_length(url_s) == 0) {
    return base_s;
  }
  zx_value b = up_urlparse(ctx, zxv_list(base_s));
  zx_value u = up_urlparse(ctx, zxv_list(url_s));
  zx_value us = zxv_get(u, zxv_string("scheme"));
  if (zxv_length(us) > 0) {
    return url_s;
  }
  zx_value bs = zxv_get(b, zxv_string("scheme"));
  zx_value bn = zxv_get(b, zxv_string("netloc"));
  zx_value un = zxv_get(u, zxv_string("netloc"));
  if (zxv_length(un) > 0) {
    return unparse_impl(zxv_list(bs, un, zxv_get(u, zxv_string("path")),
                                 zxv_get(u, zxv_string("params")),
                                 zxv_get(u, zxv_string("query")),
                                 zxv_get(u, zxv_string("fragment"))),
                        1);
  }
  zx_value upath = zxv_get(u, zxv_string("path"));
  if (zxv_length(upath) == 0) {
    zx_value bpath = zxv_get(b, zxv_string("path"));
    zx_value bq = zxv_length(zxv_get(u, zxv_string("query"))) > 0
                      ? zxv_get(u, zxv_string("query"))
                      : zxv_get(b, zxv_string("query"));
    return unparse_impl(zxv_list(bs, bn, bpath, zxv_get(b, zxv_string("params")), bq,
                                 zxv_get(u, zxv_string("fragment"))),
                        1);
  }
  char *up = py_cstr(upath, NULL);
  char *bp = py_cstr(zxv_get(b, zxv_string("path")), NULL);
  char *merged;
  if (up[0] == '/') {
    merged = py_strdup(up);
  } else {
    const char *slash = strrchr(bp, '/');
    size_t prefix = slash ? (size_t)(slash - bp + 1) : 0;
    merged = (char *)malloc(prefix + strlen(up) + 2);
    if (prefix) {
      memcpy(merged, bp, prefix);
    } else if (zxv_length(bn) > 0) {
      merged[0] = '/';
      prefix = 1;
    }
    strcpy(merged + prefix, up);
  }
  free(up);
  free(bp);
  char *norm = normalize_url_path(merged);
  free(merged);
  zx_value out = unparse_impl(
      zxv_list(bs, bn, zxv_string(norm), zxv_get(u, zxv_string("params")),
               zxv_get(u, zxv_string("query")), zxv_get(u, zxv_string("fragment"))),
      1);
  free(norm);
  return out;
}

static void zx_module_init(void) {
  zxv_export("quote", zxv_bind(up_quote, zxv_undefined()),
             "(string: string, safe?: string) => string");
  zxv_export("quote_plus", zxv_bind(up_quote_plus, zxv_undefined()),
             "(string: string, safe?: string) => string");
  zxv_export("unquote", zxv_bind(up_unquote, zxv_undefined()),
             "(string: string) => string");
  zxv_export("unquote_plus", zxv_bind(up_unquote_plus, zxv_undefined()),
             "(string: string) => string");
  zxv_export("parse_qsl", zxv_bind(up_parse_qsl, zxv_undefined()),
             "(qs: string, keep_blank_values?: boolean) => any[]");
  zxv_export("parse_qs", zxv_bind(up_parse_qs, zxv_undefined()),
             "(qs: string, keep_blank_values?: boolean) => Record<string, string[]>");
  zxv_export("urlencode", zxv_bind(up_urlencode, zxv_undefined()),
             "(query: any, doseq?: boolean) => string");
  zxv_export("urlparse", zxv_bind(up_urlparse, zxv_undefined()),
             "(url: string) => any");
  zxv_export("urlsplit", zxv_bind(up_urlsplit, zxv_undefined()),
             "(url: string) => any");
  zxv_export("urlunparse", zxv_bind(up_urlunparse, zxv_undefined()),
             "(parts: any) => string");
  zxv_export("urlunsplit", zxv_bind(up_urlunsplit, zxv_undefined()),
             "(parts: any) => string");
  zxv_export("urljoin", zxv_bind(up_urljoin, zxv_undefined()),
             "(base: string, url: string) => string");
}
