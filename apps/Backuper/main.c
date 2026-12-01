#define _GNU_SOURCE
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <math.h>
#include <getopt.h>
#include <error.h>
#include <errno.h>
#include <ftw.h>
#include <math.h>
#include <sys/stat.h>
#include <limits.h>
#include <errno.h>
#include <time.h>

#include <archive.h>
#include <archive_entry.h>

static const char version[] = "1.0.0";

enum {
  IGNORE_DAYS_OPTION = CHAR_MAX + 1,
  DEBUG_OPTION,
  HELP_OPTION,
  VERSION_OPTION
};

static struct option const long_options[] = {
  {"ignore-days", no_argument, NULL, IGNORE_DAYS_OPTION},
  {"debug",       no_argument, NULL, DEBUG_OPTION},
  {"help",        no_argument, NULL, HELP_OPTION},
  {"version",     no_argument, NULL, VERSION_OPTION},
  {NULL, 0, NULL, 0}
};

static const char output_hbar[] =
  "--------------------------------------------------------------------------------";
static const int maxAgeDays = 10;

static bool ignore_days = false;
static bool debug = false;

static struct archive *walk_out;
static struct archive *walk_disk;
static size_t walk_source_len;
static dev_t walk_self_dev;
static ino_t walk_self_ino;

static int walk_entry(const char *path, const struct stat *st,
                      int type, struct FTW *ftw);
static bool make_tar(const char *source, const char *archive_path);
static bool get_current_date(char *buf, size_t size);
static void check_directory(char const *dir);
static bool parse_date(const char *date_string, time_t *out);
static bool is_backup_file (DIR *dir, const char *name, time_t *out);
static bool has_recent_backup (const char *directory);
static bool find_newest_backup (const char *directory, char *buf, size_t size);
static bool add_entry (struct archive *out, struct archive *disk,
                       const char *path, const char *name, const struct stat *st);
static void strip_trailing_slashes(char *path);

_Noreturn static void
usage (int status)
{
  if (status != EXIT_SUCCESS) {
    fprintf(stderr, "Try '%s --help' for more information.\n",
                 program_invocation_name);
  }
  else {
    printf("Usage: %s [OPTION]... SOURCE DEST\n",
                program_invocation_name);
    fputs("Back up the SOURCE directory into a tar archive in DEST.\n"
               "\n",
               stdout);
    printf("      --ignore-days     ignore backup age of %d days and "
                "make a backup\n",
                maxAgeDays);
    fputs( "      --debug           print more information to the output\n"
                "      --help            display this help and exit\n"
                "      --version         output version information and exit\n",
                stdout);
  }

  exit(status);
}

int main (int argc, char** argv)
{
  int option_id;
  while ((option_id = getopt_long(argc, argv, "", long_options, NULL)) != -1) {
    switch (option_id) {
    case IGNORE_DAYS_OPTION:
      ignore_days = true;
      break;
    case DEBUG_OPTION:
      debug = true;
      break;
    case HELP_OPTION:
      usage(EXIT_SUCCESS);
    case VERSION_OPTION:
      printf("heresy-backuper %s\n", version);
      return EXIT_SUCCESS;
    default:
      usage(EXIT_FAILURE);
    }
  }

  int n_operands = argc - optind;
  if (n_operands < 1) {
    error(0, 0, "missing operand");
    usage(EXIT_FAILURE);
  }
  if (n_operands < 2) {
    error(0, 0, "missing destination directory operand after '%s'",
          argv[optind]);
    usage(EXIT_FAILURE);
  }
  if (n_operands > 2) {
    error(0, 0, "extra operand '%s'", argv[optind + 2]);
    usage(EXIT_FAILURE);
  }

  check_directory(argv[optind]);
  check_directory(argv[optind + 1]);

  char* source_directory = argv[optind];
  char* destination_directory = argv[optind + 1];
  strip_trailing_slashes(source_directory);
  strip_trailing_slashes(destination_directory);

  if (debug) {
    puts(output_hbar);
    puts("app arguments:");
    printf("source directory: %s\n", source_directory);
    printf("destination directory: %s\n", destination_directory);
    printf("ignore max days between two backups: %s\n",
           ignore_days ? "true" : "false");
    printf("max age before the new backup (days): %d\n", maxAgeDays);
    printf("debug: %s\n", debug ? "true" : "false");
    puts(output_hbar);
  }

  char current_date[sizeof("YYYY-MM-DD")];
  if (!get_current_date(current_date, sizeof(current_date))) {
    error(EXIT_FAILURE, 0, "cannot determine the current date");
  }
  if (debug) {
    puts(output_hbar);
    printf("current date %s\n", current_date);
    puts(output_hbar);
  }

  char result_archive_path[PATH_MAX];
  int result_archive_path_length = snprintf(result_archive_path,
                                            sizeof(result_archive_path),
                                            "%s/%s.tar",
                                            destination_directory,
                                            current_date);
  if (result_archive_path_length < 0
      || (size_t) result_archive_path_length >= sizeof(result_archive_path)) {
    error(EXIT_FAILURE, 0, "path too long: '%s'", destination_directory);
  }

  if (debug) {
    puts(output_hbar);
    printf("result archive path: %s\n", result_archive_path);
    puts(output_hbar);
  }

  if (has_recent_backup(destination_directory) && !ignore_days) {
    char newest_backup[PATH_MAX];
    if (!find_newest_backup(destination_directory,
                            newest_backup, sizeof(newest_backup))) {
      error(EXIT_FAILURE, 0, "cannot find the newest backup in '%s'",
            destination_directory);
    }
    printf("max age before the new backup (days): %d\n", maxAgeDays);
    printf("the last backup is fresh: %s\n", newest_backup);

    return EXIT_SUCCESS;
  }
  
  return make_tar(source_directory, result_archive_path)
    ? EXIT_SUCCESS : EXIT_FAILURE;
}

static bool
get_current_date (char *buf, size_t size)
{
  time_t now = time(NULL);
  struct tm *local_tm = localtime(&now);
  if (local_tm == NULL) return false;

  return strftime(buf, size, "%Y-%m-%d", local_tm) != 0;
}

static bool
add_entry (struct archive *out, struct archive *disk,
           const char *path, const char *name, const struct stat *st)
{
  bool ok = false;
  bool regular = false;
  FILE *in = NULL;
  struct archive_entry *entry = archive_entry_new();

  archive_entry_copy_sourcepath(entry, path);
  archive_entry_set_pathname(entry, name);
  if (archive_read_disk_entry_from_file(disk, entry, -1, st) < ARCHIVE_WARN) {
    error(0, 0, "%s", archive_error_string(disk));
    goto cleanup;
  }

  regular = archive_entry_filetype(entry) == AE_IFREG;
  if (regular) {
    in = fopen(path, "rb");
    if (in == NULL) {
      error(0, errno, "cannot open '%s'", path);
      goto cleanup;
    }
  }

  if (archive_write_header(out, entry) != ARCHIVE_OK) {
    error(0, 0, "%s", archive_error_string(out));
    goto cleanup;
  }
  printf("added: %s\n", archive_entry_pathname(entry));

  if (regular) {
    char buffer[8192];
    size_t n;
    while ((n = fread(buffer, 1, sizeof(buffer), in)) > 0) {
      if (archive_write_data(out, buffer, n) < 0) {
        error(0, 0, "%s", archive_error_string(out));
        goto cleanup;
      }
    }

    if (ferror(in)) {
      error(0, errno, "cannot read '%s'", path);
      goto cleanup;
    }
  }

  ok = true;

 cleanup:
  if (in != NULL) fclose(in);
  archive_entry_free(entry);
  return ok;
}

static bool
parse_date (const char *date_string, time_t *out)
{
  int year, month, day;

  if (strlen(date_string) != sizeof("YYYY-MM-DD") - 1
      || sscanf(date_string, "%4d-%2d-%2d", &year, &month, &day) != 3) {
    return false;
  }

  struct tm date = {0};
  date.tm_year  = year - 1900;
  date.tm_mon   = month - 1;
  date.tm_mday  = day;
  date.tm_hour  = 12; /* use noon instead of midnight because DST */
  date.tm_isdst = -1; /* let mktime work out DST */

  time_t seconds = mktime(&date);
  if (seconds == -1 || date.tm_mday != day || date.tm_mon != month -1) {
    return false;
  }

  if (out) {
    *out = seconds;
  }

  return true;
}

static bool
is_backup_file (DIR *dir, const char *name, time_t *out)
{
  char date[sizeof("YYYY-MM-DD")];
  size_t date_len = sizeof(date) - 1;

  if (strlen(name) != date_len + strlen(".tar")
      || strcmp(name + date_len, ".tar") != 0) {
    return false;
  }

  struct stat st;
  if (fstatat(dirfd(dir), name, &st, 0) != 0 || !S_ISREG(st.st_mode)) {
    return false;
  }

  memcpy(date, name, date_len);
  date[date_len] = '\0';

  return parse_date(date, out);
}

static bool
has_recent_backup (const char *directory)
{
  time_t now = time(NULL);
  struct tm today = *localtime(&now);
  today.tm_hour  = 12; /* use noon, instead of midnight, like in parse_date */
  today.tm_min   = 0;
  today.tm_sec   = 0;
  today.tm_isdst = -1;
  time_t today_noon = mktime(&today);

  DIR *dir = opendir(directory);
  if (dir == NULL) return false;

  const double seconds_per_day = 24 * 60 * 60;
  bool found = false;
  struct dirent *entry;
  while (!found && (entry = readdir(dir)) != NULL) {
    time_t date;
    if (!is_backup_file(dir, entry->d_name, &date)) continue;

    long age_days = lround(difftime(today_noon, date) / seconds_per_day);
    found = age_days >= 0 && age_days < maxAgeDays;
  }

  closedir(dir);
  return found;
}

static bool
find_newest_backup (const char *directory, char *buf, size_t size)
{
  DIR *dir = opendir(directory);
  if (dir == NULL) return false;

  char newest[sizeof("YYYY-MM-DD.tar")] = "";
  struct dirent *entry;
  while ((entry = readdir(dir)) != NULL) {
    if (!is_backup_file(dir, entry->d_name, NULL)) continue;
    if (strcmp(entry->d_name, newest) > 0) {
      strcpy(newest, entry->d_name);
    }
  }
  closedir(dir);

  if (newest[0] == '\0') return false; /* no backup found */
  int n = snprintf(buf, size, "%s/%s", directory, newest);
  return n >= 0 && (size_t) n < size;
}

static void
check_directory (char const *dir)
{
  struct stat st;

  if (stat(dir, &st) != 0) {
    error(EXIT_FAILURE, errno, "cannot access '%s'", dir);
  }

  if (!S_ISDIR(st.st_mode)) {
    error(EXIT_FAILURE, ENOTDIR, "'%s'", dir);
  }
}

static int
walk_entry (const char *path, const struct stat *st,
            int type, struct FTW *ftw) {
  if (ftw->level == 0) {
    return 0;
  }

  if (type == FTW_DNR || type == FTW_NS) {
    error(0, errno, "cannot read '%s'", path);
    return 1;
  }

  if (st->st_dev == walk_self_dev && st->st_ino == walk_self_ino) {
    return 0;
  }

  const char *name = path + walk_source_len;
  while (*name == '/') name++;

  return add_entry(walk_out, walk_disk, path, name, st) ? 0 : 1;
}

static bool
make_tar (const char *source, const char *archive_path) {
  bool ok = false;
  struct stat self;
  int rc;
  struct archive *out = archive_write_new();
  struct archive *disk = archive_read_disk_new();

  archive_write_set_format_pax_restricted(out);
  if (archive_write_open_filename(out, archive_path) != ARCHIVE_OK) {
    error(0, 0, "%s", archive_error_string(out));
    goto cleanup;
  }

  if (stat(archive_path, &self) != 0) {
    error(0, errno, "cannot access '%s'", archive_path);
    goto cleanup;
  }

  walk_out = out;
  walk_disk = disk;
  walk_source_len = strlen(source);
  walk_self_dev = self.st_dev;
  walk_self_ino = self.st_ino;

  rc = nftw(source, walk_entry, 16,FTW_PHYS);
  if (rc == -1) {
    error(0, errno, "cannot read '%s'", source);
  }

  ok = rc == 0;

 cleanup:
  archive_read_free(disk);
  if (archive_write_close(out) != ARCHIVE_OK) {
    error(0, 0, "%s", archive_error_string(out));
    ok = false;
  }
  archive_write_free(out);

  return ok;
}

static void
strip_trailing_slashes(char *path)
{
  size_t len = strlen(path);
  while (len > 1 && path[len - 1] == '/') {
    path[--len] = '\0';
  }
}
