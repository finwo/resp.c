#ifndef __FINWO_RESP_H__
#define __FINWO_RESP_H__

#include <stddef.h>

#include "finwo/buf.h"

#define RESPT_SIMPLE 0
#define RESPT_ERROR  1
#define RESPT_BULK   2
#define RESPT_INT    3
#define RESPT_ARRAY  4

typedef struct resp_object resp_object;

/// finwo/resp
/// ==========
///
/// > RESP (Redis serialization protocol) parser and encoder
///
/// Values are stored in `struct buf` from
/// [finwo/buf](https://git.finwo.net/lib/buf.c), so simple strings, errors and
/// bulk strings are binary safe and may contain NUL bytes. Use `.len`; `.dat`
/// is NUL-terminated for convenience, and that terminator is not counted in
/// `.len`.
///
/// Installation
/// ------------
///
/// ```sh
/// dep add finwo/resp
/// dep install
/// ```
///
/// Then include `lib/.dep/config.mk` in your makefile and add
/// `-Ilib/.dep/include` to your compiler flags.
///
/// Scheduler
/// ---------
///
/// [finwo/scheduler](https://git.finwo.net/lib/scheduler.c) defines
/// `FINWO_HAVE_SCHEDULER` through its `export.mk`. When that macro is set,
/// `resp_read` calls `sched_fd_await(fd, POLLIN)` before every read. Inside a
/// scheduler task that parks the task instead of blocking the thread. Outside a
/// task `sched_fd_await` returns at once and the read blocks as usual. Without
/// the macro the awaits compile out.
///
/// resp does not list the scheduler as a dependency, so a consumer decides
/// whether it is present.
///
/// Usage
/// -----
///
/// ```C
/// #include "finwo/resp.h"
///
/// resp_object *cmd = resp_array_init();
/// resp_array_append_simple(cmd, "GET");
///
/// struct buf arg = {0};
/// buf_append(&arg, "key", 3);
/// resp_array_append_bulk(cmd, &arg);
/// buf_clear(&arg);
///
/// struct buf out = {0};
/// if (resp_serialize(cmd, &out) == 0) {
///   write(fd, out.dat, out.len);
///   buf_clear(&out);
/// }
/// resp_free(cmd);
/// ```
///
/// Reading from a socket:
///
/// ```C
/// resp_object *reply = resp_read(fd);
/// if (reply) {
///   const struct buf *value = resp_map_get_buf(reply, "key");
///   if (value) write(1, value->dat, value->len);
///   resp_free(reply);
/// }
/// ```
///
/// API
/// ---
///
/// ### Structures
///
/// <details>
///   <summary>resp_object</summary>
///
///   Every value carries a `type`, an `is_null` flag for null bulk strings and
///   null arrays, and a union holding the payload.
///
///   Types are `RESPT_SIMPLE`, `RESPT_ERROR`, `RESPT_BULK`, `RESPT_INT` and
///   `RESPT_ARRAY`.
///<C
struct resp_object {
  int type;
  int is_null;
  union {
    struct buf s;
    long long  i;
    struct {
      resp_object *elem;
      size_t       n;
    } arr;
  } u;
};
///>
/// </details>
///
/// ### Reading
///
/// <details>
///   <summary>resp_read(fd)</summary>
///
///   Reads one value from a file descriptor. Blocks on it, or parks the calling
///   scheduler task when `FINWO_HAVE_SCHEDULER` is defined.
///
///   Returns a new object, or NULL on error or incomplete data. The caller owns
///   the result and must call `resp_free()`.
///<C
resp_object *resp_read(int fd);
///>
/// </details>
/// <details>
///   <summary>resp_read_buf(buf, len, out_obj)</summary>
///
///   Parses one value from an in-memory buffer. When `*out_obj` is NULL a new
///   object is created; when it is an array, the parsed value is appended to
///   it.
///
///   Returns the number of bytes consumed, 0 when only whitespace was consumed,
///   or a negative value when more data is needed or the input is invalid.
///<C
int resp_read_buf(const char *buf, size_t len, resp_object **out_obj);
///>
/// </details>
///
/// ### Encoding
///
/// <details>
///   <summary>resp_serialize(o, out_buf)</summary>
///
///   Appends the encoded form of `o` to `out_buf`. The appended data is
///   NUL-terminated, not counted in `out_buf->len`.
///
///   Returns 0 on success. The caller owns `out_buf` and must call
///   `buf_clear()`.
///<C
int resp_serialize(const resp_object *o, struct buf *out_buf);
///>
/// </details>
/// <details>
///   <summary>resp_encode_array(argc, argv, out_buf)</summary>
///
///   Appends an array header followed by each encoded argument to `out_buf`.
///
///   Returns 0 on success. The caller owns `out_buf` and must call
///   `buf_clear()`.
///<C
int resp_encode_array(int argc, const resp_object *const *argv, struct buf *out_buf);
///>
/// </details>
///
/// ### Construction
///
/// <details>
///   <summary>resp_array_init()</summary>
///
///   Returns a new empty array. The caller owns the result and must call
///   `resp_free()`.
///<C
resp_object *resp_array_init(void);
///>
/// </details>
/// <details>
///   <summary>resp_simple_init(value)</summary>
///
///   Returns a new simple string. The caller owns the result and must call
///   `resp_free()`.
///<C
resp_object *resp_simple_init(const char *value);
///>
/// </details>
/// <details>
///   <summary>resp_error_init(value)</summary>
///
///   Returns a new error value. The caller owns the result and must call
///   `resp_free()`.
///<C
resp_object *resp_error_init(const char *value);
///>
/// </details>
/// <details>
///   <summary>resp_array_append_obj(destination, value)</summary>
///
///   Appends `value` to an array. Takes ownership of `value`.
///<C
int resp_array_append_obj(resp_object *destination, resp_object *value);
///>
/// </details>
/// <details>
///   <summary>resp_array_append_simple(destination, str)</summary>
///
///   Appends a simple string. The string is copied.
///<C
int resp_array_append_simple(resp_object *destination, const char *str);
///>
/// </details>
/// <details>
///   <summary>resp_array_append_error(destination, str)</summary>
///
///   Appends an error. The string is copied.
///<C
int resp_array_append_error(resp_object *destination, const char *str);
///>
/// </details>
/// <details>
///   <summary>resp_array_append_bulk(destination, value)</summary>
///
///   Appends a bulk string. The contents of `value` are copied, including
///   embedded NUL bytes. `value` may be freed after the call.
///<C
int resp_array_append_bulk(resp_object *destination, const struct buf *value);
///>
/// </details>
/// <details>
///   <summary>resp_array_append_int(destination, i)</summary>
///
///   Appends an integer.
///<C
int resp_array_append_int(resp_object *destination, long long i);
///>
/// </details>
///
/// ### Maps
///
/// RESP arrays are used as flat key/value maps: an even number of elements,
/// keys in the even slots.
///
/// <details>
///   <summary>resp_map_get(o, key)</summary>
///
///   Returns a pointer to the value stored under `key`, or NULL. The pointer
///   refers into `o` and must not be freed.
///<C
resp_object *resp_map_get(const resp_object *o, const char *key);
///>
/// </details>
/// <details>
///   <summary>resp_map_get_buf(o, key)</summary>
///
///   Returns the bulk or simple string stored under `key`, or NULL when the key
///   is missing or holds another type. The pointer refers into `o` and must not
///   be freed.
///<C
const struct buf *resp_map_get_buf(const resp_object *o, const char *key);
///>
/// </details>
/// <details>
///   <summary>resp_map_set(map, key, value)</summary>
///
///   Sets `key` to `value`, appending both when the key does not exist yet.
///   Takes ownership of `value`.
///<C
void resp_map_set(resp_object *map, const char *key, resp_object *value);
///>
/// </details>
///
/// ### Lifetime
///
/// <details>
///   <summary>resp_free(o)</summary>
///
///   Frees `o` and all nested data.
///<C
void resp_free(resp_object *o);
///>
/// </details>
/// <details>
///   <summary>resp_deep_copy(o)</summary>
///
///   Returns a copy of `o`. The caller owns the result and must call
///   `resp_free()`.
///<C
resp_object *resp_deep_copy(const resp_object *o);
///>
/// </details>
///
/// Testing
/// -------
///
/// ```sh
/// make test
/// ```
///
/// The scheduler integration lives in its own dep project in `test/scheduler`,
/// which keeps the scheduler out of resp's dependency list. It is not part of
/// `make test`:
///
/// ```sh
/// cd test/scheduler
/// dep install
/// make run
/// ```
///
/// License
/// -------
///
/// resp.c source code is available under the [MIT License](LICENSE.md).

#endif // __FINWO_RESP_H__

