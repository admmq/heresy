/* rename main() from main.c */
#define main backuper 
#include "../main.c"
#undef main

#include <assert.h>

static void test_parse_date(void);
static void test_strip_trailing_slashes(void);

int main (void)
{
  test_parse_date();
  test_strip_trailing_slashes();
  puts("all unit tests passed");
  return 0;
}

static void
test_parse_date (void)
{
  time_t t;

  assert(parse_date("2026-11-30", &t));
  struct tm *tm = localtime(&t);
  assert(tm->tm_year == 2026 - 1900);
  assert(tm->tm_mon == 10);
  assert(tm->tm_mday == 30);
  assert(tm->tm_hour == 12);

  assert(parse_date("2028-02-29", NULL)); 

  assert(!parse_date("2026-02-29", NULL));
  assert(!parse_date("2026-02-30", NULL));
  assert(!parse_date("2026-04-31", NULL));
  assert(!parse_date("2026-13-01", NULL));
  assert(!parse_date("2026-00-10", NULL));

  assert(!parse_date("", NULL));
  assert(!parse_date("2026-1-5", NULL));
  assert(!parse_date("2026/11/30", NULL));
  assert(!parse_date("2026-11-30-old", NULL));
  assert(!parse_date("notadate!!", NULL));
}

static void
test_strip_trailing_slashes (void)
{
  char a[] = "src";    strip_trailing_slashes(a); assert(strcmp(a, "src") == 0);
  char b[] = "src/";   strip_trailing_slashes(b); assert(strcmp(b, "src") == 0);
  char c[] = "src///"; strip_trailing_slashes(c); assert(strcmp(c, "src") == 0);
  char d[] = "a/b/";   strip_trailing_slashes(d); assert(strcmp(d, "a/b") == 0);
  char e[] = "/";      strip_trailing_slashes(e); assert(strcmp(e, "/") == 0);
  char f[] = "//";     strip_trailing_slashes(f); assert(strcmp(f, "/") == 0);
  char g[] = "";       strip_trailing_slashes(g); assert(strcmp(g, "") == 0);
}
