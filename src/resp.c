#include "resp.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef FINWO_HAVE_SCHEDULER
#include <finwo/scheduler.h>
#include <poll.h>
#endif

#define MAX_BULK_LEN (256 * 1024)
#define LINE_BUF     4096

static void resp_free_internal(resp_object *o);

/* Appends a NUL terminator that is not counted in len */
static int resp_buf_terminate(struct buf *b) {
  if (!b) return -1;
  if (buf_append_byte(b, '\0') != 0) return -1;
  b->len--;
  return 0;
}

/* Replaces the contents of b with dat/len, terminated */
static int resp_buf_set(struct buf *b, const char *dat, size_t len) {
  if (!b) return -1;
  buf_clear(b);
  if (len > 0 && buf_append(b, dat, len) != 0) {
    buf_clear(b);
    return -1;
  }
  if (resp_buf_terminate(b) != 0) {
    buf_clear(b);
    return -1;
  }
  return 0;
}

int resp_read_buf(const char *buf, size_t len, resp_object **out_obj) {
  if (!out_obj) return -1;

  const char *start     = buf;
  const char *p         = buf;
  size_t      remaining = len;

  // We need at least 1 byte
  if (len <= 0) return -1;

  // Ensure we have memory to place data in
  resp_object *output = *out_obj;
  if (!output) {
    *out_obj = output = calloc(1, sizeof(resp_object));
    if (!output) return -1;
  }

  // Skip empty lines (only \r\n)
  if (p[0] == '\r' || p[0] == '\n') {
    while (remaining > 0 && (p[0] == '\r' || p[0] == '\n')) {
      p++;
      remaining--;
    }
    if (remaining == 0) return 0;  // only whitespace, need more data
  }

  // Consume first character for object type detection
  int type_c = p[0];
  remaining--;
  p++;

  // And act accordingly
  switch ((char)type_c) {
    case '+':
      output->type = output->type ? output->type : RESPT_SIMPLE;
      if (output->type != RESPT_SIMPLE) {
        return -2;  // Mismatching types
      }
      // Read until \r\n, don't include \r\n in string
      {
        size_t i = 0;
        char   line[LINE_BUF];
        int    found_crlf = 0;
        while (i + 1 < LINE_BUF && remaining > 0) {
          if (remaining >= 2 && p[0] == '\r' && p[1] == '\n') {
            p += 2;
            remaining -= 2;
            found_crlf = 1;
            break;
          }
          line[i++] = p[0];
          p++;
          remaining--;
        }
        if (!found_crlf) {
          return -1;  // Incomplete, need more data
        }
        line[i] = '\0';
        if (resp_buf_set(&output->u.s, line, i) != 0) {
          return -1;
        }
      }
      break;

    case '-':
      output->type = output->type ? output->type : RESPT_ERROR;
      if (output->type != RESPT_ERROR) {
        return -2;  // Mismatching types
      }
      // Read until \r\n, don't include \r\n in string
      {
        size_t i = 0;
        char   line[LINE_BUF];
        int    found_crlf = 0;
        while (i + 1 < LINE_BUF && remaining > 0) {
          if (remaining >= 2 && p[0] == '\r' && p[1] == '\n') {
            p += 2;
            remaining -= 2;
            found_crlf = 1;
            break;
          }
          line[i++] = p[0];
          p++;
          remaining--;
        }
        if (!found_crlf) {
          return -1;  // Incomplete, need more data
        }
        line[i] = '\0';
        if (resp_buf_set(&output->u.s, line, i) != 0) {
          return -1;
        }
      }
      break;

    case ':':
      output->type = output->type ? output->type : RESPT_INT;
      if (output->type != RESPT_INT) {
        return -2;  // Mismatching types
      }
      // Read until \r\n, don't include \r\n in string
      // value = strtoll(line);
      {
        size_t i = 0;
        char   line[LINE_BUF];
        int    found_crlf = 0;
        while (i + 1 < LINE_BUF && remaining > 0) {
          if (remaining >= 2 && p[0] == '\r' && p[1] == '\n') {
            p += 2;
            remaining -= 2;
            found_crlf = 1;
            break;
          }
          line[i++] = p[0];
          p++;
          remaining--;
        }
        if (!found_crlf) {
          return -1;  // Incomplete, need more data
        }
        line[i]     = '\0';
        output->u.i = strtoll(line, NULL, 10);
      }
      break;

    case '$':
      output->type = output->type ? output->type : RESPT_BULK;
      if (output->type != RESPT_BULK) {
        return -2;  // Mismatching types
      }
      // Read until \r\n, don't include \r\n in string
      // data_length = strtoll(line);
      {
        size_t i = 0;
        char   line[LINE_BUF];
        int    found_crlf = 0;
        while (i + 1 < LINE_BUF && remaining > 0) {
          if (remaining >= 2 && p[0] == '\r' && p[1] == '\n') {
            p += 2;
            remaining -= 2;
            found_crlf = 1;
            break;
          }
          line[i++] = p[0];
          p++;
          remaining--;
        }
        if (!found_crlf) {
          return -1;  // Incomplete, need more data
        }
        line[i]          = '\0';
        long data_length = strtol(line, NULL, 10);

        if (data_length < -1) {
          return -1;  // Invalid length
        } else if (data_length == -1) {
          output->is_null = 1;
          buf_clear(&output->u.s);
        } else if (data_length == 0) {
          // Null bulk string or empty string - need \r\n

          if (remaining >= 2 && p[0] == '\r' && p[1] == '\n') {
            p += 2;
            remaining -= 2;
          } else {
            return -1;  // Incomplete, need more data
          }
          output->is_null = 0;
          if (resp_buf_set(&output->u.s, "", 0) != 0) {
            return -1;
          }
        } else {
          // Read data_length bytes
          if ((size_t)data_length > remaining) {
            return -1;  // not enough data
          }
          output->is_null = 0;
          if (resp_buf_set(&output->u.s, p, (size_t)data_length) != 0) {
            return -1;
          }
          p += data_length;
          remaining -= data_length;
          // Skip \r\n
          if (remaining >= 2 && p[0] == '\r' && p[1] == '\n') {
            p += 2;
            remaining -= 2;
          } else {
            buf_clear(&output->u.s);
            return -1;  // Incomplete, need more data
          }
        }
      }
      break;

    case '*':
      output->type = output->type ? output->type : RESPT_ARRAY;
      if (output->type != RESPT_ARRAY) {
        return -2;  // Mismatching types
      }
      // Read until \r\n, don't include \r\n in string
      // items = strtoll(line);
      {
        size_t i = 0;
        char   line[LINE_BUF];
        int    found_crlf = 0;
        while (i + 1 < LINE_BUF && remaining > 0) {
          if (remaining >= 2 && p[0] == '\r' && p[1] == '\n') {
            p += 2;
            remaining -= 2;
            found_crlf = 1;
            break;
          }
          line[i++] = p[0];
          p++;
          remaining--;
        }
        if (!found_crlf) {
          return -1;  // Incomplete, need more data
        }
        line[i]    = '\0';
        long items = strtol(line, NULL, 10);

        if ((items < 0 && items != -1) || items > 65536) {
          return -1;
        }

        output->is_null = items == -1;
        size_t count    = items > 0 ? (size_t)items : 0;

        // Initialize array if needed
        if (!output->u.arr.elem) {
          output->u.arr.n    = 0;
          output->u.arr.elem = NULL;
        }

        for (size_t j = 0; j < count; j++) {
          if (remaining == 0) {
            return -1;
          }
          resp_object *element          = NULL;
          int          element_consumed = resp_read_buf(p, remaining, &element);
          if (element_consumed <= 0) {
            return -1;
          }
          if (resp_array_append_obj(output, element) != 0) {
            resp_free(element);
            return -1;
          }
          p += element_consumed;
          remaining -= element_consumed;
        }
      }
      break;

    default:
      return -1;
  }

  return (int)(p - start);
}

static int resp_read_byte(int fd) {
  unsigned char c;
  ssize_t       n;
  do {
#ifdef FINWO_HAVE_SCHEDULER
    sched_fd_await(fd, POLLIN);
#endif
    n = read(fd, &c, 1);
  } while (n < 0 && errno == EINTR);
  if (n != 1) {
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return -2;
    return -1;
  }
  return (int)c;
}

static int resp_read_line(int fd, char *buf, size_t buf_size) {
  size_t i    = 0;
  int    prev = -1;
  while (i + 1 < buf_size) {
    int b = resp_read_byte(fd);
    if (b < 0) return -1;
    if (prev == '\r' && b == '\n') {
      buf[i - 1] = '\0';
      return 0;
    }
    prev     = b;
    buf[i++] = (char)b;
  }
  return -1;
}

resp_object *resp_read(int fd) {
  int type_c = resp_read_byte(fd);
  if (type_c < 0) return NULL;
  if (type_c == -2) return NULL;
  resp_object *o = calloc(1, sizeof(resp_object));
  if (!o) return NULL;
  char line[LINE_BUF];
  switch ((char)type_c) {
    case '+':
      o->type = RESPT_SIMPLE;
      if (resp_read_line(fd, line, sizeof(line)) != 0) {
        free(o);
        return NULL;
      }
      if (resp_buf_set(&o->u.s, line, strlen(line)) != 0) {
        free(o);
        return NULL;
      }
      break;
    case '-':
      o->type = RESPT_ERROR;
      if (resp_read_line(fd, line, sizeof(line)) != 0) {
        free(o);
        return NULL;
      }
      if (resp_buf_set(&o->u.s, line, strlen(line)) != 0) {
        free(o);
        return NULL;
      }
      break;
    case ':':
      {
        if (resp_read_line(fd, line, sizeof(line)) != 0) {
          free(o);
          return NULL;
        }
        o->type = RESPT_INT;
        o->u.i  = (long long)strtoll(line, NULL, 10);
        break;
      }
    case '$':
      {
        if (resp_read_line(fd, line, sizeof(line)) != 0) {
          free(o);
          return NULL;
        }
        long len = strtol(line, NULL, 10);
        if ((len < 0 && len != -1) || len > (long)MAX_BULK_LEN) {
          free(o);
          return NULL;
        }
        o->type = RESPT_BULK;
        if (len == -1) {
          o->is_null = 1;
        } else if (len == 0) {
          if (resp_buf_set(&o->u.s, "", 0) != 0) {
            free(o);
            return NULL;
          }
          if (resp_read_line(fd, line, sizeof(line)) != 0) {
            buf_clear(&o->u.s);
            free(o);
            return NULL;
          }
        } else {
          char *tmp = malloc((size_t)len);
          if (!tmp) {
            free(o);
            return NULL;
          }
          size_t got = 0;
          while (got < (size_t)len) {
#ifdef FINWO_HAVE_SCHEDULER
            sched_fd_await(fd, POLLIN);
#endif
            ssize_t n = read(fd, tmp + got, (size_t)len - got);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) {
              free(tmp);
              free(o);
              return NULL;
            }
            got += (size_t)n;
          }
          if (resp_buf_set(&o->u.s, tmp, (size_t)len) != 0) {
            free(tmp);
            free(o);
            return NULL;
          }
          free(tmp);
          if (resp_read_byte(fd) != '\r' || resp_read_byte(fd) != '\n') {
            buf_clear(&o->u.s);
            free(o);
            return NULL;
          }
        }
        break;
      }
    case '*':
      {
        if (resp_read_line(fd, line, sizeof(line)) != 0) {
          free(o);
          return NULL;
        }
        long n = strtol(line, NULL, 10);
        if ((n < 0 && n != -1) || n > 65536) {
          free(o);
          return NULL;
        }
        o->type       = RESPT_ARRAY;
        o->is_null    = n == -1;
        o->u.arr.n    = n > 0 ? (size_t)n : 0;
        o->u.arr.elem = n > 0 ? calloc((size_t)n, sizeof(resp_object)) : NULL;
        if (n > 0 && !o->u.arr.elem) {
          free(o);
          return NULL;
        }
        for (size_t i = 0; i < o->u.arr.n; i++) {
          resp_object *sub = resp_read(fd);
          if (!sub) {
            for (size_t j = 0; j < i; j++) resp_free_internal(&o->u.arr.elem[j]);
            free(o->u.arr.elem);
            free(o);
            return NULL;
          }
          o->u.arr.elem[i] = *sub;
          free(sub);
        }
        break;
      }
    default:
      free(o);
      return NULL;
  }
  return o;
}

static void resp_free_internal(resp_object *o) {
  if (!o) return;
  if (o->type == RESPT_SIMPLE || o->type == RESPT_ERROR || o->type == RESPT_BULK) {
    buf_clear(&o->u.s);
  } else if (o->type == RESPT_ARRAY) {
    for (size_t i = 0; i < o->u.arr.n; i++) resp_free_internal(&o->u.arr.elem[i]);
    free(o->u.arr.elem);
  }
}

void resp_free(resp_object *o) {
  resp_free_internal(o);
  free(o);
}

resp_object *resp_deep_copy(const resp_object *o) {
  if (!o) return NULL;
  resp_object *c = (resp_object *)calloc(1, sizeof(resp_object));
  if (!c) return NULL;
  c->type    = o->type;
  c->is_null = o->is_null;
  if (o->type == RESPT_SIMPLE || o->type == RESPT_ERROR || o->type == RESPT_BULK) {
    if (resp_buf_set(&c->u.s, o->u.s.dat, o->u.s.len) != 0) {
      free(c);
      return NULL;
    }
    return c;
  }
  if (o->type == RESPT_INT) {
    c->u.i = o->u.i;
    return c;
  }
  if (o->type == RESPT_ARRAY) {
    c->u.arr.n    = o->u.arr.n;
    c->u.arr.elem = o->u.arr.n ? (resp_object *)calloc(o->u.arr.n, sizeof(resp_object)) : NULL;
    if (o->u.arr.n && !c->u.arr.elem) {
      free(c);
      return NULL;
    }
    for (size_t i = 0; i < o->u.arr.n; i++) {
      resp_object *sub = resp_deep_copy(&o->u.arr.elem[i]);
      if (!sub) {
        for (size_t j = 0; j < i; j++) resp_free_internal(&c->u.arr.elem[j]);
        free(c->u.arr.elem);
        free(c);
        return NULL;
      }
      c->u.arr.elem[i] = *sub;
      free(sub);
    }
    return c;
  }
  free(c);
  return NULL;
}

resp_object *resp_map_get(const resp_object *o, const char *key) {
  if (!o || !key || o->type != RESPT_ARRAY) return NULL;
  size_t n = o->u.arr.n;
  if (n & 1) return NULL;
  size_t klen = strlen(key);
  for (size_t i = 0; i < n; i += 2) {
    const resp_object *k = &o->u.arr.elem[i];
    if (k->type != RESPT_BULK && k->type != RESPT_SIMPLE) continue;
    if (!k->u.s.dat) continue;
    if (k->u.s.len == klen && (klen == 0 || memcmp(k->u.s.dat, key, klen) == 0) && i + 1 < n) {
      return (resp_object *)&o->u.arr.elem[i + 1];
    }
  }
  return NULL;
}

const struct buf *resp_map_get_buf(const resp_object *o, const char *key) {
  resp_object *val = resp_map_get(o, key);
  if (!val) return NULL;
  if (val->type == RESPT_BULK || val->type == RESPT_SIMPLE) return &val->u.s;
  return NULL;
}

void resp_map_set(resp_object *o, const char *key, resp_object *value) {
  if (!o || !key || o->type != RESPT_ARRAY) return;
  size_t klen = strlen(key);
  for (size_t i = 0; i + 1 < o->u.arr.n; i += 2) {
    const resp_object *k = &o->u.arr.elem[i];
    if (k->type != RESPT_BULK && k->type != RESPT_SIMPLE) continue;
    if (!k->u.s.dat) continue;
    if (k->u.s.len == klen && (klen == 0 || memcmp(k->u.s.dat, key, klen) == 0) &&
        i + 1 < o->u.arr.n) {
      resp_free_internal(&o->u.arr.elem[i + 1]);
      o->u.arr.elem[i + 1] = *value;
      free(value);
      return;
    }
  }
  struct buf key_buf = {.alloc = NULL, .dat = (char *)key, .len = klen, .cap = 0};
  resp_array_append_bulk(o, &key_buf);
  resp_array_append_obj(o, value);
}

static int resp_append_object(struct buf *buf, const resp_object *o) {
  if (!buf || !o) return -1;
  char header[32];
  int  hlen;
  switch (o->type) {
    case RESPT_SIMPLE:
    case RESPT_ERROR:
      {
        if (buf_append_byte(buf, o->type == RESPT_SIMPLE ? '+' : '-') != 0) return -1;
        if (o->u.s.len > 0 && buf_append(buf, o->u.s.dat, o->u.s.len) != 0) return -1;
        if (buf_append(buf, "\r\n", 2) != 0) return -1;
        break;
      }
    case RESPT_INT:
      hlen = snprintf(header, sizeof(header), ":%lld\r\n", (long long)o->u.i);
      if (hlen < 0 || buf_append(buf, header, (size_t)hlen) != 0) return -1;
      break;
    case RESPT_BULK:
      {
        if (o->is_null) {
          if (buf_append(buf, "$-1\r\n", 5) != 0) return -1;
          break;
        }
        hlen = snprintf(header, sizeof(header), "$%zu\r\n", o->u.s.len);
        if (hlen < 0 || buf_append(buf, header, (size_t)hlen) != 0) return -1;
        if (o->u.s.len > 0 && buf_append(buf, o->u.s.dat, o->u.s.len) != 0) return -1;
        if (buf_append(buf, "\r\n", 2) != 0) return -1;
        break;
      }
    case RESPT_ARRAY:
      {
        if (o->is_null) {
          if (buf_append(buf, "*-1\r\n", 5) != 0) return -1;
          break;
        }
        size_t n = o->u.arr.n;
        hlen     = snprintf(header, sizeof(header), "*%zu\r\n", n);
        if (hlen < 0 || buf_append(buf, header, (size_t)hlen) != 0) return -1;
        for (size_t i = 0; i < n; i++) {
          if (resp_append_object(buf, &o->u.arr.elem[i]) != 0) return -1;
        }
        break;
      }
    default:
      return -1;
  }
  return 0;
}

int resp_encode_array(int argc, const resp_object *const *argv, struct buf *out_buf) {
  if (!out_buf) return -1;
  char header[32];
  int  hlen = snprintf(header, sizeof(header), "*%d\r\n", argc);
  if (hlen < 0 || buf_append(out_buf, header, (size_t)hlen) != 0) return -1;
  for (int i = 0; i < argc; i++) {
    if (resp_append_object(out_buf, argv[i]) != 0) return -1;
  }
  return resp_buf_terminate(out_buf);
}

int resp_serialize(const resp_object *o, struct buf *out_buf) {
  if (!out_buf) return -1;
  if (resp_append_object(out_buf, o) != 0) return -1;
  return resp_buf_terminate(out_buf);
}

resp_object *resp_array_init(void) {
  resp_object *o = calloc(1, sizeof(resp_object));
  if (!o) return NULL;
  o->type       = RESPT_ARRAY;
  o->u.arr.n    = 0;
  o->u.arr.elem = NULL;
  return o;
}

resp_object *resp_simple_init(const char *value) {
  resp_object *o = calloc(1, sizeof(resp_object));
  if (!o) return NULL;
  o->type = RESPT_SIMPLE;
  if (resp_buf_set(&o->u.s, value ? value : "", value ? strlen(value) : 0) != 0) {
    free(o);
    return NULL;
  }
  return o;
}

int resp_array_append_obj(resp_object *destination, resp_object *value) {
  if (!destination || destination->type != RESPT_ARRAY || !value) return -1;
  size_t       n        = destination->u.arr.n;
  resp_object *new_elem = realloc(destination->u.arr.elem, (n + 1) * sizeof(resp_object));
  if (!new_elem) return -1;
  destination->u.arr.elem    = new_elem;
  destination->u.arr.elem[n] = *value;
  destination->u.arr.n++;
  free(value);
  return 0;
}

resp_object *resp_error_init(const char *value) {
  resp_object *o = calloc(1, sizeof(resp_object));
  if (!o) return NULL;
  o->type = RESPT_ERROR;
  if (resp_buf_set(&o->u.s, value ? value : "", value ? strlen(value) : 0) != 0) {
    free(o);
    return NULL;
  }
  return o;
}

int resp_array_append_simple(resp_object *destination, const char *str) {
  resp_object *o = calloc(1, sizeof(resp_object));
  if (!o) return -1;
  o->type = RESPT_SIMPLE;
  if (resp_buf_set(&o->u.s, str ? str : "", str ? strlen(str) : 0) != 0) {
    free(o);
    return -1;
  }
  if (resp_array_append_obj(destination, o) != 0) {
    buf_clear(&o->u.s);
    free(o);
    return -1;
  }
  return 0;
}

int resp_array_append_error(resp_object *destination, const char *str) {
  resp_object *o = calloc(1, sizeof(resp_object));
  if (!o) return -1;
  o->type = RESPT_ERROR;
  if (resp_buf_set(&o->u.s, str ? str : "", str ? strlen(str) : 0) != 0) {
    free(o);
    return -1;
  }
  if (resp_array_append_obj(destination, o) != 0) {
    buf_clear(&o->u.s);
    free(o);
    return -1;
  }
  return 0;
}

int resp_array_append_bulk(resp_object *destination, const struct buf *value) {
  resp_object *o = calloc(1, sizeof(resp_object));
  if (!o) return -1;
  o->type = RESPT_BULK;
  if (resp_buf_set(&o->u.s, value ? value->dat : NULL, value ? value->len : 0) != 0) {
    free(o);
    return -1;
  }
  if (resp_array_append_obj(destination, o) != 0) {
    buf_clear(&o->u.s);
    free(o);
    return -1;
  }
  return 0;
}

int resp_array_append_int(resp_object *destination, long long i) {
  resp_object *o = malloc(sizeof(resp_object));
  if (!o) return -1;
  o->type = RESPT_INT;
  o->u.i  = i;
  return resp_array_append_obj(destination, o);
}
