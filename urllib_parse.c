#include "uri_reference.h"
#include "../bytes/percent.h"
#include "../python/py_common.h"
#include "../python/py_text.h"
#include "../python/py_case.h"
#include "../python/py_equal.h"
#include "../text/uri.h"
#include <zx.h>

static char *percent_encode(const char *s, size_t len, const char *safe, int plus) {
  char *out = zx_percent_encode(s, len, safe, plus);
  if (!out) {
    py_throw("MemoryError", "cannot encode URL");
  }
  return out;
}

static char *percent_decode(const char *s, size_t len, int plus, size_t *out_len) {
  char *out = zx_percent_decode(s, len, plus, out_len);
  if (!out) {
    py_throw("MemoryError", "cannot decode URL");
  }
  return out;
}

static char *up_input(zx_value input, size_t *len) {
  return py_is_bytes(input) ? (char *)py_bytes_data(input, len) : py_cstr(input, len);
}

static zx_value up_quote_impl(zx_value args, int plus) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = up_input(py_require_arg(args, n, 0, kw, "string"), &len);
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
  char *s = up_input(py_require_arg(args, n, 0, kw, "string"), &len);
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

static zx_value up_quote_from_bytes(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  uint8_t *data = py_bytes_data(py_require_arg(args, n, 0, kw, "bytes"), &len);
  char *safe = py_cstr(py_arg(args, n, 1, kw, "safe", zxv_string("/")), NULL);
  char *out = percent_encode((const char *)data, len, safe, 0);
  zx_value res = zxv_string(out);
  free(data);
  free(safe);
  free(out);
  return res;
}

static zx_value up_unquote_to_bytes(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *s = up_input(py_require_arg(args, n, 0, kw, "string"), &len);
  size_t out_len = 0;
  char *dec = percent_decode(s, len, 0, &out_len);
  zx_value res = py_make_bytes((const uint8_t *)dec, out_len);
  free(s);
  free(dec);
  return res;
}

/* ---- query strings ---- */

static zx_value up_parse_qsl(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  size_t len = 0;
  char *qs = py_cstr(py_require_arg(args, n, 0, kw, "qs"), &len);
  int keep_blank =
      zxv_truth(py_arg(args, n, 1, kw, "keep_blank_values", zxv_boolean(0)));
  char sep = '&';
  zx_value sep_v = py_arg(args, n, 6, kw, "separator", zxv_undefined());
  if (!py_absent(sep_v) && zxv_length(sep_v) > 0) {
    sep = (char)zxv_char_code(sep_v, 0);
  }
  zx_value out = zxv_array();
  size_t idx = 0, i = 0;
  while (i < len) {
    size_t start = i;
    while (i < len && qs[i] != sep) {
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
  (void)ctx;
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
  char *safe = py_cstr(py_arg(args, n, 2, kw, "safe", zxv_string("")), NULL);
  int is_dict = !zxv_is_array(q) && zxv_equal(zxv_typeof(q), zxv_string("object")) &&
                py_absent(zxv_get(q, zxv_string("_fields")));
  zx_value pairs = is_dict ? py_map_entries(q) : py_to_array(q);
  zx_value parts = zxv_array();
  size_t plen = (size_t)zxv_length(pairs), oidx = 0;
  for (size_t i = 0; i < plen; i++) {
    zx_value pair = zxv_get(pairs, zxv_number((double)i));
    size_t klen = 0;
    char *k = py_cstr(zxv_get(pair, zxv_number(0)), &klen);
    char *ek = percent_encode(k, klen, safe, 1);
    zx_value val = zxv_get(pair, zxv_number(1));
    int is_list = zxv_is_array(val);
    if (doseq && is_list) {
      size_t vcount = (size_t)zxv_length(val);
      for (size_t j = 0; j < vcount; j++) {
        size_t vlen = 0;
        char *vs = py_cstr(zxv_get(val, zxv_number((double)j)), &vlen);
        char *ev = percent_encode(vs, vlen, safe, 1);
        zxv_set(
            parts, zxv_number((double)oidx++),
            zxv_concat(zxv_string(ek), zxv_concat(zxv_string("="), zxv_string(ev))));
        free(vs);
        free(ev);
      }
    } else {
      size_t vlen = 0;
      char *vs = py_cstr(val, &vlen);
      char *ev = percent_encode(vs, vlen, safe, 1);
      zxv_set(parts, zxv_number((double)oidx++),
              zxv_concat(zxv_string(ek), zxv_concat(zxv_string("="), zxv_string(ev))));
      free(vs);
      free(ev);
    }
    free(k);
    free(ek);
  }
  free(safe);
  return py_join(zxv_string("&"), parts);
}

static const char *const UP_USES_RELATIVE[] = {
    "",      "file", "ftp",      "gopher", "http",  "https", "imap",
    "mms",   "nntp", "prospero", "rtsp",   "rtsps", "rtspu", "sftp",
    "shttp", "svn",  "svn+ssh",  "wais",   "ws",    "wss",   NULL};
static const char *const UP_USES_NETLOC[] = {
    "",      "file",    "ftp",           "git",   "git+ssh", "gopher", "http",
    "https", "imap",    "itms-services", "mms",   "nfs",     "nntp",   "prospero",
    "rsync", "rtsp",    "rtsps",         "rtspu", "sftp",    "shttp",  "snews",
    "svn",   "svn+ssh", "telnet",        "wais",  "ws",      "wss",    NULL};
static const char *const UP_USES_PARAMS[] = {
    "",      "ftp",   "hdl",  "http",  "https", "imap", "mms", "prospero", "rtsp",
    "rtsps", "rtspu", "sftp", "shttp", "sip",   "sips", "tel", NULL};

static int up_in_scheme_list(const char *scheme, const char *const *list) {
  for (size_t i = 0; list[i]; i++) {
    if (!strcmp(scheme, list[i])) {
      return 1;
    }
  }
  return 0;
}

static Value up_field(Value v, int bytes) {
  if (bytes == py_is_bytes(v)) {
    return v;
  }
  size_t n = 0;
  char *s = bytes ? py_cstr(v, &n) : (char *)py_bytes_data(v, &n);
  for (size_t i = 0; i < n; i++) {
    if ((unsigned char)s[i] > 127) {
      free(s);
      py_throw(bytes ? "UnicodeEncodeError" : "UnicodeDecodeError",
               "expected ASCII URL");
    }
  }
  Value out = bytes ? py_make_bytes((const uint8_t *)s, n) : py_str_n(s, n);
  free(s);
  return out;
}

static Value up_join_parts(Value parts, int params) {
  Value scheme = up_field(zx_get(parts, 0), 0);
  Value host = up_field(zx_get(parts, 1), 0);
  Value path = up_field(zx_get(parts, 2), 0);
  Value query = up_field(zx_get(parts, params ? 4 : 3), 0);
  Value frag = up_field(zx_get(parts, params ? 5 : 4), 0);
  if (params) {
    Value p = up_field(zx_get(parts, 3), 0);
    if (zx_length(p)) {
      path = zx_join(path, ";", p);
    }
  }
  char *name = py_cstr(scheme, NULL);
  int authority = zx_length(host) ||
                  (name[0] && (!zx_length(path) || zx_char_code(path, 0) == '/') &&
                   up_in_scheme_list(name, UP_USES_NETLOC));
  free(name);
  if (authority) {
    path = zx_join("//", host,
                   zx_length(path) && zx_char_code(path, 0) != '/' ? "/" : "", path);
  } else if (zx_length(path) >= 2 && zx_char_code(path, 0) == '/' &&
             zx_char_code(path, 1) == '/') {
    path = zx_join("//", path);
  }
  return zx_join(scheme, zx_length(scheme) ? ":" : "", path,
                 zx_length(query) ? "?" : "", query, zx_length(frag) ? "#" : "", frag);
}

static Value up_result_geturl(Value self, Value args) {
  (void)args;
  Value out;
  if (zx_length(self) == 2) {
    Value frag = up_field(zx_get(self, 1), 0);
    out = zx_join(up_field(zx_get(self, 0), 0), zx_length(frag) ? "#" : "", frag);
  } else {
    out = up_join_parts(self, zx_length(self) == 6);
  }
  return up_field(out, zx_truth(zx_get(self, "$bytes_kind")));
}

static Value up_make_result(int count, int bytes, Value values);

static Value up_convert_result(Value self, Value args) {
  (void)args;
  int bytes = !zx_truth(zx_get(self, "$bytes_kind"));
  Value values = zx_array();
  for (int i = 0; i < zx_length(self); i++) {
    zx_set(values, i, up_field(zx_get(self, i), bytes));
  }
  return up_make_result(zx_length(self), bytes, values);
}

static Value up_count(Value self, Value args) {
  if (zx_length(args) != 1) {
    py_throw("TypeError", "count requires one argument");
  }
  int count = 0;
  for (int i = 0; i < zx_length(self); i++) {
    count += py_equal(zx_get(self, i), zx_get(args, 0));
  }
  return zx(count);
}

static int up_bound(Value v, int length) {
  if (!zxv_is_number(v) || py_is_float(v)) {
    py_throw("TypeError", "expected integer index");
  }
  double n = zx_number(v);
  if (n < 0) {
    n += length;
  }
  return n < 0 ? 0 : n > length ? length : (int)n;
}

static Value up_index(Value self, Value args) {
  int n = zx_length(args), length = zx_length(self);
  if (n < 1 || n > 3) {
    py_throw("TypeError", "index requires one to three arguments");
  }
  int start = n > 1 ? up_bound(zx_get(args, 1), length) : 0;
  int stop = n > 2 ? up_bound(zx_get(args, 2), length) : length;
  int at = py_index(self, zx_get(args, 0), start, stop);
  if (at < 0) {
    py_throw("ValueError", "tuple.index(x): x not in tuple");
  }
  return zx(at);
}

/* Keep the original field's type and spelling in a failed conversion. */
static Value up_port_repr(Value text, int bytes) {
  int quote =
      zxv_find(text, zx("'"), 0) >= 0 && zxv_find(text, zx("\""), 0) < 0 ? '"' : '\'';
  Value pieces = zx_list(zx(bytes ? "b" : ""), zxv_char(quote));
  for (size_t at = 0; at < (size_t)zx_length(text);) {
    unsigned cp = py_string_point(text, &at);
    if (cp == (unsigned)quote || cp == '\\') {
      zxv_append(pieces, zx("\\"));
    } else if (cp == '\t' || cp == '\n' || cp == '\r') {
      zxv_append(pieces, zx(cp == '\t' ? "\\t" : cp == '\n' ? "\\n" : "\\r"));
      continue;
    } else if (cp < 32 ||
               (cp >= 127 &&
                !zx_truth(zxv_call1(zxv_import("ziran/python/printable.c", "printable"),
                                    zx(cp))))) {
      char escape[12];
      snprintf(escape, sizeof escape,
               cp < 256     ? "\\x%02x"
               : cp < 65536 ? "\\u%04x"
                            : "\\U%08x",
               cp);
      zxv_append(pieces, zx(escape));
      continue;
    }
    zxv_append(pieces, py_string_character(cp));
  }
  zxv_append(pieces, zxv_char(quote));
  return zxv_join_items(pieces, zx(""));
}

/* Reading .port first validates the entire token, then checks the range. */
static Value up_port(Value field, Value args) {
  (void)args;
  Value text = zx_get(field, 0);
  if (!zx_length(text)) {
    return zx_null();
  }
  int port = 0;
  for (int i = 0; i < zx_length(text); i++) {
    int c = zx_char_code(text, i);
    if (c < '0' || c > '9') {
      py_throw_val("ValueError",
                   zx_join("Port could not be cast to integer value as ",
                           up_port_repr(text, zx_truth(zx_get(field, 1)))));
    }
    if (port <= 65535) {
      port = port * 10 + c - '0';
    }
  }
  if (port > 65535) {
    py_throw("ValueError", "Port out of range 0-65535");
  }
  return zx(port);
}

static void up_authority(Value values, int bytes) {
  Value netloc = up_field(zx_get(values, 1), 0);
  int at = zxv_find_last(netloc, zx("@"), INFINITY);
  Value user = zx_null(), password = zx_null();
  if (at >= 0) {
    int colon = zxv_find(netloc, zx(":"), 0);
    if (colon < 0 || colon >= at) {
      colon = at;
    } else {
      password = up_field(zxv_units(netloc, colon + 1, at - colon - 1), bytes);
    }
    user = up_field(zxv_units(netloc, 0, colon), bytes);
  }
  zx_set(values, "username", user);
  zx_set(values, "password", password);
  int start = at + 1, end = zx_length(netloc);
  int colon = zxv_find(netloc, zx(":"), start);
  if (start < end && zx_char_code(netloc, start) == '[') {
    int close = zxv_find(netloc, zx("]"), start + 1);
    if (close >= 0) {
      start++;
      end = close;
      colon = zxv_find(netloc, zx(":"), close + 1);
    }
  } else if (colon >= 0) {
    end = colon;
  }
  Value host = zxv_units(netloc, start, end - start);
  int zone = zxv_find(host, zx("%"), 0);
  host = zone < 0 ? py_lower(host)
                  : zx_join(py_lower(zxv_units(host, 0, zone)),
                            zxv_units(host, zone, zx_length(host) - zone));
  zx_set(values, "hostname", zx_length(host) ? up_field(host, bytes) : zx_null());
  Value port =
      colon < 0 ? zx("") : zxv_units(netloc, colon + 1, zx_length(netloc) - colon - 1);
  zxv_define_property(
      values, zx("port"),
      zx_props("get", zxv_bind(up_port, zx_list(port, zx_bool(bytes)))));
}

static Value up_make_result(int count, int bytes, Value values) {
  if (zx_length(values) != count) {
    py_throw("TypeError", "wrong number of URL components");
  }
  Value names =
      count == 2   ? zx_list("url", "fragment")
      : count == 5 ? zx_list("scheme", "netloc", "path", "query", "fragment")
                   : zx_list("scheme", "netloc", "path", "params", "query", "fragment");
  for (int i = 0; i < count; i++) {
    zxv_set(values, zx_get(names, i), zx_get(values, i));
  }
  if (count != 2) {
    up_authority(values, bytes);
  }
  zx_set(values, "count", zxv_bind(up_count, values));
  zx_set(values, "index", zxv_bind(up_index, values));
  zx_set(values, "_fields", py_tuple_from_array(names));
  zx_set(values, "$bytes_kind", zx_bool(bytes));
  zx_set(values, "geturl", zxv_bind(up_result_geturl, values));
  zx_set(values, bytes ? "decode" : "encode", zxv_bind(up_convert_result, values));
  return py_tuple_from_array(values);
}

static Value up_parse(Value input, Value default_scheme, int fragments, int params,
                      int named) {
  int bytes = py_is_bytes(input);
  size_t len = 0;
  char *s = py_cstr(up_field(input, 0), &len);
  size_t i = 0, n = 0;
  while (i < len && (unsigned char)s[i] <= 32) {
    i++;
  }
  for (; i < len; i++) {
    if (s[i] != '\t' && s[i] != '\r' && s[i] != '\n') {
      s[n++] = s[i];
    }
  }
  ZiranUri uri;
  ziran_uri_split(s, n, fragments, &uri);
  for (i = 0; i < uri.scheme_len; i++) {
    if (s[i] >= 'A' && s[i] <= 'Z') {
      s[i] += 'a' - 'A';
    }
  }
  Value scheme =
      uri.scheme_len ? py_str_n(s, uri.scheme_len) : up_field(default_scheme, 0);
  Value netloc = py_str_n(s + uri.authority, uri.authority_len);
  size_t end = uri.path + uri.path_len;
  Value param = zx("");
  if (params) {
    char *name = py_cstr(scheme, NULL);
    if (up_in_scheme_list(name, UP_USES_PARAMS)) {
      i = end;
      while (i > uri.path && s[i - 1] != '/') {
        i--;
      }
      while (i < end && s[i] != ';') {
        i++;
      }
      if (i < end) {
        param = py_str_n(s + i + 1, end - i - 1);
        end = i;
      }
    }
    free(name);
  }
  Value path = py_str_n(s + uri.path, end - uri.path);
  Value query = py_str_n(s + uri.query, uri.query_len);
  Value frag = py_str_n(s + uri.fragment, uri.fragment_len);
  free(s);
  Value values = params ? zx_list(scheme, netloc, path, param, query, frag)
                        : zx_list(scheme, netloc, path, query, frag);
  if (bytes) {
    for (int j = 0; j < zx_length(values); j++) {
      zx_set(values, j, up_field(zx_get(values, j), 1));
    }
  }
  return named ? up_make_result(params ? 6 : 5, bytes, values) : values;
}

static Value up_parse_args(Value args, int params) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  return up_parse(
      py_require_arg(args, n, 0, kw, "url"), py_arg(args, n, 1, kw, "scheme", zx("")),
      zx_truth(py_arg(args, n, 2, kw, "allow_fragments", zx_bool(1))), params, 1);
}

static Value up_urlparse(Value ctx, Value args) {
  (void)ctx;
  return up_parse_args(args, 1);
}

static Value up_urlsplit(Value ctx, Value args) {
  (void)ctx;
  return up_parse_args(args, 0);
}

static Value up_unparse(Value args, int params) {
  Value parts = py_to_array(zx_get(args, 0));
  if (zx_length(parts) != 5 + params) {
    py_throw("ValueError", "wrong number of URL components");
  }
  return up_field(up_join_parts(parts, params), py_is_bytes(zx_get(parts, 0)));
}

static Value up_urlunparse(Value ctx, Value args) {
  (void)ctx;
  return up_unparse(args, 1);
}

static Value up_urlunsplit(Value ctx, Value args) {
  (void)ctx;
  return up_unparse(args, 0);
}

static Value up_urldefrag(Value ctx, Value args) {
  (void)ctx;
  Value input = zx_get(args, 0), parts = up_parse(input, zx(""), 1, 1, 0);
  Value fragment = zx_get(parts, 5);
  zx_set(parts, 5, "");
  int bytes = py_is_bytes(input);
  size_t len;
  char *s = py_cstr(up_field(input, 0), &len);
  int has_hash = memchr(s, '#', len) != NULL;
  free(s);
  return up_make_result(
      2, bytes,
      zx_list(has_hash ? up_field(up_join_parts(parts, 1), bytes) : input, fragment));
}

static zx_value up_ctor_parse(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_make_result(6, 0, py_to_array(args));
}

static zx_value up_ctor_split(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_make_result(5, 0, py_to_array(args));
}

static zx_value up_ctor_defrag(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_make_result(2, 0, py_to_array(args));
}

static zx_value up_ctor_parse_bytes(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_make_result(6, 1, py_to_array(args));
}

static zx_value up_ctor_split_bytes(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_make_result(5, 1, py_to_array(args));
}

static zx_value up_ctor_defrag_bytes(zx_value ctx, zx_value args) {
  (void)ctx;
  return up_make_result(2, 1, py_to_array(args));
}

static Value up_urljoin(Value ctx, Value args) {
  (void)ctx;
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value base = py_require_arg(args, n, 0, kw, "base"),
        url = py_require_arg(args, n, 1, kw, "url");
  if (!zx_length(base)) {
    return url;
  }
  if (!zx_length(url)) {
    return base;
  }
  int fragments = zx_truth(py_arg(args, n, 2, kw, "allow_fragments", zx_bool(1)));
  int bytes = py_is_bytes(base);
  if (bytes != py_is_bytes(url)) {
    py_throw("TypeError", "cannot mix bytes and text URLs");
  }
  Value b = up_parse(up_field(base, 0), zx(""), fragments, 1, 0);
  Value scheme = zx_get(b, 0);
  Value u = up_parse(up_field(url, 0), scheme, fragments, 1, 0);
  char *name = py_cstr(scheme, NULL);
  int relative = up_in_scheme_list(name, UP_USES_RELATIVE),
      netloc = up_in_scheme_list(name, UP_USES_NETLOC);
  free(name);
  if (!relative || !zx_equal(scheme, zx_get(u, 0))) {
    return url;
  }
  if (netloc && zx_length(zx_get(u, 1))) {
    return up_field(up_join_parts(u, 1), bytes);
  }
  if (netloc) {
    zx_set(u, 1, zx_get(b, 1));
  }
  if (!zx_length(zx_get(u, 2)) && !zx_length(zx_get(u, 3))) {
    zx_set(u, 2, zx_get(b, 2));
    zx_set(u, 3, zx_get(b, 3));
    if (!zx_length(zx_get(u, 4))) {
      zx_set(u, 4, zx_get(b, 4));
    }
  } else {
    char *base_path = py_cstr(zx_get(b, 2), NULL),
         *ref_path = py_cstr(zx_get(u, 2), NULL);
    char *path = ziran_uri_merge_path(base_path, ref_path, zx_length(zx_get(u, 1)) != 0,
                                      ZIRAN_URI_COLLAPSE_RELATIVE | ZIRAN_URI_POP_ROOT);
    free(base_path);
    free(ref_path);
    if (!path) {
      py_throw("MemoryError", "cannot resolve URL path");
    }
    zx_set(u, 2, *path ? py_str_n(path, strlen(path)) : zx("/"));
    free(path);
  }
  return up_field(up_join_parts(u, 1), bytes);
}

static Value up_idna(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw), len;
  char *input = py_cstr(py_require_arg(args, n, 0, kw, "host"), &len);
  char out[1024];
  size_t bytes = ziran_idna(input, len, zx_truth(ctx), out, sizeof out);
  free(input);
  if (!bytes) {
    py_throw("ValueError", "invalid international domain name");
  }
  return py_str_n(out, bytes);
}

static Value up_uri_valid(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw), len;
  char *input = py_cstr(py_require_arg(args, n, 0, kw, "url"), &len);
  ZiranUri u;
  int web = zx_truth(ctx);
  int valid =
      len == strlen(input) && uri_parse_reference(input, &u, web) && u.scheme_len;
  free(input);
  return zx_bool(valid);
}

static Value up_uri_resolve(Value ctx, Value args) {
  (void)ctx;
  Value kw;
  size_t n = py_split_args(args, &kw), bn, rn;
  Value b = py_require_arg(args, n, 0, kw, "base"),
        r = py_require_arg(args, n, 1, kw, "reference");
  char *base = py_cstr(b, &bn), *ref = py_cstr(r, &rn);
  char *out =
      bn == strlen(base) && rn == strlen(ref) ? ziran_uri_resolve(base, ref) : NULL;
  free(base);
  free(ref);
  if (!out) {
    py_throw("ValueError", "invalid URI or reference");
  }
  Value result = py_str_n(out, strlen(out));
  free(out);
  return result;
}

static void zx_module_init(void) {
  zxv_export("quote", zxv_bind(up_quote, zxv_undefined()));
  zxv_export("quote_plus", zxv_bind(up_quote_plus, zxv_undefined()));
  zxv_export("unquote", zxv_bind(up_unquote, zxv_undefined()));
  zxv_export("unquote_plus", zxv_bind(up_unquote_plus, zxv_undefined()));
  zxv_export("quote_from_bytes", zxv_bind(up_quote_from_bytes, zxv_undefined()));
  zxv_export("unquote_to_bytes", zxv_bind(up_unquote_to_bytes, zxv_undefined()));
  zxv_export("parse_qsl", zxv_bind(up_parse_qsl, zxv_undefined()));
  zxv_export("parse_qs", zxv_bind(up_parse_qs, zxv_undefined()));
  zxv_export("urlencode", zxv_bind(up_urlencode, zxv_undefined()));
  zxv_export("urlparse", zxv_bind(up_urlparse, zxv_undefined()));
  zxv_export("urlsplit", zxv_bind(up_urlsplit, zxv_undefined()));
  zxv_export("urlunparse", zxv_bind(up_urlunparse, zxv_undefined()));
  zxv_export("urlunsplit", zxv_bind(up_urlunsplit, zxv_undefined()));
  zxv_export("urljoin", zxv_bind(up_urljoin, zxv_undefined()));
  zxv_export("urldefrag", zxv_bind(up_urldefrag, zxv_undefined()));
  zxv_export("ParseResult", zxv_bind(up_ctor_parse, zxv_undefined()));
  zxv_export("SplitResult", zxv_bind(up_ctor_split, zxv_undefined()));
  zxv_export("DefragResult", zxv_bind(up_ctor_defrag, zxv_undefined()));
  zxv_export("ParseResultBytes", zxv_bind(up_ctor_parse_bytes, zxv_undefined()));
  zxv_export("SplitResultBytes", zxv_bind(up_ctor_split_bytes, zxv_undefined()));
  zxv_export("DefragResultBytes", zxv_bind(up_ctor_defrag_bytes, zxv_undefined()));
  zxv_export("idna_ascii", zxv_bind(up_idna, zx_bool(0)));
  zxv_export("idna_unicode", zxv_bind(up_idna, zx_bool(1)));
  zxv_export("uri_valid", zxv_bind(up_uri_valid, zx_bool(0)));
  zxv_export("url_valid", zxv_bind(up_uri_valid, zx_bool(1)));
  zxv_export("uri_resolve", zxv_bind(up_uri_resolve, zx_bool(0)));
}
