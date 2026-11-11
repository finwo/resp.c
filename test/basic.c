/*
 * RESP encoding and decoding tests using finwo/assert.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/resp.h"
#include "test.h"

/* Write encoded buf to pipe, read back one RESP value. Caller resp_frees result. */
static resp_object *round_trip(const char *buf, size_t len) {
  int fd[2];
  if (pipe(fd) != 0) return NULL;
  ssize_t n = write(fd[1], buf, len);
  close(fd[1]);
  if (n != (ssize_t)len) {
    close(fd[0]);
    return NULL;
  }
  resp_object *o = resp_read(fd[0]);
  close(fd[0]);
  return o;
}

void test_resp_encode_decode_bulk(void) {
  struct buf         payload = {.alloc = NULL, .dat = (char *)"hello", .len = 5, .cap = 0};
  resp_object        bulk    = {.type = RESPT_BULK, .u = {.s = payload}};
  const resp_object *av[]    = {&bulk};
  struct buf         out     = {0};
  ASSERT_EQUALS(0, resp_encode_array(1, av, &out));
  ASSERT("encoded", out.len > 0);
  resp_object *dec = round_trip(out.dat, out.len);
  ASSERT("decode non-NULL", dec != NULL);
  ASSERT_EQUALS(RESPT_ARRAY, dec->type);
  ASSERT_EQUALS(1, (int)dec->u.arr.n);
  ASSERT_EQUALS(RESPT_BULK, dec->u.arr.elem[0].type);
  ASSERT_EQUALS(5, (int)dec->u.arr.elem[0].u.s.len);
  ASSERT("payload", memcmp(dec->u.arr.elem[0].u.s.dat, "hello", 5) == 0);
  ASSERT_EQUALS('\0', dec->u.arr.elem[0].u.s.dat[5]);
  resp_free(dec);
  buf_clear(&out);
}

void test_resp_encode_decode_int(void) {
  resp_object        iobj = {.type = RESPT_INT, .u = {.i = -42}};
  const resp_object *av[] = {&iobj};
  struct buf         out  = {0};
  ASSERT_EQUALS(0, resp_encode_array(1, av, &out));
  resp_object *dec = round_trip(out.dat, out.len);
  ASSERT("decode non-NULL", dec != NULL);
  ASSERT_EQUALS(RESPT_ARRAY, dec->type);
  ASSERT_EQUALS(1, (int)dec->u.arr.n);
  ASSERT_EQUALS(RESPT_INT, dec->u.arr.elem[0].type);
  ASSERT_EQUALS(-42, (int)dec->u.arr.elem[0].u.i);
  resp_free(dec);
  buf_clear(&out);
}

void test_resp_encode_decode_array_of_strings(void) {
  struct buf         key     = {.alloc = NULL, .dat = (char *)"key", .len = 3, .cap = 0};
  struct buf         val     = {.alloc = NULL, .dat = (char *)"value", .len = 5, .cap = 0};
  resp_object        k       = {.type = RESPT_BULK, .u = {.s = key}};
  resp_object        v       = {.type = RESPT_BULK, .u = {.s = val}};
  const resp_object *av[]    = {&k, &v};
  struct buf         out     = {0};
  ASSERT_EQUALS(0, resp_encode_array(2, av, &out));
  resp_object *dec = round_trip(out.dat, out.len);
  ASSERT("decode non-NULL", dec != NULL);
  ASSERT_EQUALS(RESPT_ARRAY, dec->type);
  ASSERT_EQUALS(2, (int)dec->u.arr.n);
  ASSERT_EQUALS(RESPT_BULK, dec->u.arr.elem[0].type);
  ASSERT_EQUALS(RESPT_BULK, dec->u.arr.elem[1].type);
  ASSERT("key", dec->u.arr.elem[0].u.s.len == 3 &&
                    memcmp(dec->u.arr.elem[0].u.s.dat, "key", 3) == 0);
  ASSERT("value", dec->u.arr.elem[1].u.s.len == 5 &&
                      memcmp(dec->u.arr.elem[1].u.s.dat, "value", 5) == 0);
  resp_free(dec);
  buf_clear(&out);
}

void test_resp_encode_decode_embedded_nul(void) {
  struct buf         payload = {.alloc = NULL, .dat = (char *)"a\0b", .len = 3, .cap = 0};
  resp_object        bulk    = {.type = RESPT_BULK, .u = {.s = payload}};
  const resp_object *av[]    = {&bulk};
  struct buf         out     = {0};
  ASSERT_EQUALS(0, resp_encode_array(1, av, &out));
  resp_object *dec = round_trip(out.dat, out.len);
  ASSERT("decode non-NULL", dec != NULL);
  ASSERT_EQUALS(RESPT_ARRAY, dec->type);
  ASSERT_EQUALS(1, (int)dec->u.arr.n);
  ASSERT_EQUALS(RESPT_BULK, dec->u.arr.elem[0].type);
  ASSERT_EQUALS(3, (int)dec->u.arr.elem[0].u.s.len);
  ASSERT("payload", memcmp(dec->u.arr.elem[0].u.s.dat, "a\0b", 3) == 0);
  ASSERT_EQUALS('\0', dec->u.arr.elem[0].u.s.dat[3]);
  resp_free(dec);
  buf_clear(&out);
}

void test_resp_encode_decode_null_bulk(void) {
  resp_object        bulk = {.type = RESPT_BULK, .is_null = 1};
  const resp_object *av[] = {&bulk};
  struct buf         out  = {0};
  ASSERT_EQUALS(0, resp_encode_array(1, av, &out));
  resp_object *dec = round_trip(out.dat, out.len);
  ASSERT("decode non-NULL", dec != NULL);
  ASSERT_EQUALS(RESPT_ARRAY, dec->type);
  ASSERT_EQUALS(1, (int)dec->u.arr.n);
  ASSERT_EQUALS(RESPT_BULK, dec->u.arr.elem[0].type);
  ASSERT_EQUALS(1, dec->u.arr.elem[0].is_null);
  ASSERT_EQUALS(0, (int)dec->u.arr.elem[0].u.s.len);
  resp_free(dec);
  buf_clear(&out);
}

void test_resp_encode_decode_null_array(void) {
  resp_object        arr = {.type = RESPT_ARRAY, .is_null = 1};
  const resp_object *av[] = {&arr};
  struct buf         out  = {0};
  ASSERT_EQUALS(0, resp_encode_array(1, av, &out));
  resp_object *dec = round_trip(out.dat, out.len);
  ASSERT("decode non-NULL", dec != NULL);
  ASSERT_EQUALS(RESPT_ARRAY, dec->type);
  ASSERT_EQUALS(1, (int)dec->u.arr.n);
  ASSERT_EQUALS(RESPT_ARRAY, dec->u.arr.elem[0].type);
  ASSERT_EQUALS(1, dec->u.arr.elem[0].is_null);
  ASSERT_EQUALS(0, (int)dec->u.arr.elem[0].u.arr.n);
  resp_free(dec);
  buf_clear(&out);
}

void test_resp_map_get_buf(void) {
  struct buf   key_a = {.alloc = NULL, .dat = (char *)"a", .len = 1, .cap = 0};
  struct buf   val_1 = {.alloc = NULL, .dat = (char *)"1", .len = 1, .cap = 0};
  struct buf   key_b = {.alloc = NULL, .dat = (char *)"b", .len = 1, .cap = 0};
  struct buf   val_2 = {.alloc = NULL, .dat = (char *)"2", .len = 1, .cap = 0};
  resp_object  k1    = {.type = RESPT_BULK, .u = {.s = key_a}};
  resp_object  v1    = {.type = RESPT_BULK, .u = {.s = val_1}};
  resp_object  k2    = {.type = RESPT_BULK, .u = {.s = key_b}};
  resp_object  v2    = {.type = RESPT_BULK, .u = {.s = val_2}};
  resp_object *map   = calloc(1, sizeof(resp_object));
  ASSERT("map alloc", map != NULL);
  map->type          = RESPT_ARRAY;
  map->u.arr.n       = 4;
  map->u.arr.elem    = calloc(4, sizeof(resp_object));
  map->u.arr.elem[0] = k1;
  map->u.arr.elem[1] = v1;
  map->u.arr.elem[2] = k2;
  map->u.arr.elem[3] = v2;
  const struct buf *a = resp_map_get_buf(map, "a");
  const struct buf *b = resp_map_get_buf(map, "b");
  ASSERT("a present", a != NULL);
  ASSERT("b present", b != NULL);
  ASSERT("a value", a->len == 1 && memcmp(a->dat, "1", 1) == 0);
  ASSERT("b value", b->len == 1 && memcmp(b->dat, "2", 1) == 0);
  ASSERT("missing key returns NULL", resp_map_get_buf(map, "c") == NULL);
  resp_free(map);
}

void test_resp_map_get_missing_key(void) {
  resp_object *map = resp_array_init();
  ASSERT("map alloc", map != NULL);
  ASSERT("missing key NULL", resp_map_get_buf(map, "x") == NULL);
  ASSERT("resp_map_get NULL", resp_map_get(map, "x") == NULL);
  resp_free(map);
}

void test_resp_map_set_replace(void) {
  resp_object *map = resp_array_init();
  ASSERT("map alloc", map != NULL);
  resp_map_set(map, "a", resp_simple_init("1"));
  ASSERT_EQUALS(2, (int)map->u.arr.n);
  resp_map_set(map, "a", resp_simple_init("2"));
  ASSERT_EQUALS(2, (int)map->u.arr.n);
  const struct buf *v = resp_map_get_buf(map, "a");
  ASSERT("value present", v != NULL);
  ASSERT_EQUALS(1, (int)v->len);
  ASSERT_EQUALS('2', v->dat[0]);
  ASSERT_EQUALS('\0', v->dat[v->len]);
  resp_free(map);
}

void test_resp_read_invalid_returns_null(void) {
  int fd[2];
  ASSERT_EQUALS(0, pipe(fd));
  if (write(fd[1], "X\r\n", 3) != 3) {
    close(fd[0]);
    close(fd[1]);
    return;
  }
  close(fd[1]);
  resp_object *o = resp_read(fd[0]);
  close(fd[0]);
  ASSERT("invalid type byte returns NULL", o == NULL);
}

int main(void) {
  RUN(test_resp_encode_decode_bulk);
  RUN(test_resp_encode_decode_int);
  RUN(test_resp_encode_decode_array_of_strings);
  RUN(test_resp_encode_decode_embedded_nul);
  RUN(test_resp_encode_decode_null_bulk);
  RUN(test_resp_encode_decode_null_array);
  RUN(test_resp_map_get_buf);
  RUN(test_resp_map_get_missing_key);
  RUN(test_resp_map_set_replace);
  RUN(test_resp_read_invalid_returns_null);
  return TEST_REPORT();
}
