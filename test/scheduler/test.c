#include <signal.h>
#include <string.h>
#include <unistd.h>

#include <finwo/scheduler.h>

#include "../../src/resp.h"
#include "../test.h"

#define TIMEOUT_SEC 10

struct fixture {
  int          fds[2];
  int          done;
  resp_object *reply;
};

static void on_alarm(int sig) {
  (void)sig;
  ssize_t n = write(2, "test timeout\n", 13);
  (void)n;
  _exit(1);
}

static int write_all(int fd, const char *dat, size_t len) {
  while (len > 0) {
    ssize_t n = write(fd, dat, len);
    if (n <= 0) return -1;
    dat += n;
    len -= (size_t)n;
  }
  return 0;
}

static void reader(void *udata) {
  struct fixture *fx = udata;
  fx->reply          = resp_read(fx->fds[0]);
  fx->done           = 1;
}

static void simple_writer(void *udata) {
  struct fixture *fx  = udata;
  resp_object    *o   = resp_simple_init("world");
  struct buf      out = {0};
  if (!o) return;
  if (resp_serialize(o, &out) == 0) write_all(fx->fds[1], out.dat, out.len);
  buf_clear(&out);
  resp_free(o);
}

static void split_writer(void *udata) {
  struct fixture *fx = udata;
  if (write_all(fx->fds[1], "$5\r\nab", 6) != 0) return;
  sched_delay(50);
  write_all(fx->fds[1], "cde\r\n", 5);
}

void test_resp_read_parks_task(void) {
  struct fixture fx = {{0}, 0, NULL};
  ASSERT_EQUALS(0, pipe(fx.fds));
  sched_init();
  sched_spawn(reader, &fx);
  sched_spawn(simple_writer, &fx);
  ASSERT_EQUALS(0, sched_main());
  ASSERT("reader finished", fx.done);
  ASSERT("reply", fx.reply != NULL);
  if (fx.reply) {
    ASSERT_EQUALS(RESPT_SIMPLE, fx.reply->type);
    ASSERT_STRING_EQUALS("world", fx.reply->u.s.dat);
    resp_free(fx.reply);
  }
  close(fx.fds[0]);
  close(fx.fds[1]);
}

void test_resp_read_split_bulk(void) {
  struct fixture fx = {{0}, 0, NULL};
  ASSERT_EQUALS(0, pipe(fx.fds));
  sched_init();
  sched_spawn(reader, &fx);
  sched_spawn(split_writer, &fx);
  ASSERT_EQUALS(0, sched_main());
  ASSERT("reader finished", fx.done);
  ASSERT("reply", fx.reply != NULL);
  if (fx.reply) {
    ASSERT_EQUALS(RESPT_BULK, fx.reply->type);
    ASSERT_EQUALS(5, (int)fx.reply->u.s.len);
    ASSERT("payload", memcmp(fx.reply->u.s.dat, "abcde", 5) == 0);
    resp_free(fx.reply);
  }
  close(fx.fds[0]);
  close(fx.fds[1]);
}

void test_resp_read_outside_task(void) {
  struct fixture fx  = {{0}, 0, NULL};
  const char    *raw = "+pong\r\n";
  ASSERT_EQUALS(0, pipe(fx.fds));
  ASSERT("write", write_all(fx.fds[1], raw, strlen(raw)) == 0);
  close(fx.fds[1]);
  fx.reply = resp_read(fx.fds[0]);
  close(fx.fds[0]);
  ASSERT("reply", fx.reply != NULL);
  if (fx.reply) {
    ASSERT_EQUALS(RESPT_SIMPLE, fx.reply->type);
    ASSERT_STRING_EQUALS("pong", fx.reply->u.s.dat);
    resp_free(fx.reply);
  }
}

int main(void) {
  signal(SIGALRM, on_alarm);
  alarm(TIMEOUT_SEC);
  RUN(test_resp_read_parks_task);
  RUN(test_resp_read_split_bulk);
  RUN(test_resp_read_outside_task);
  return TEST_REPORT();
}
