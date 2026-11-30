// g++ -std=c++17 -g main.cc -larchive -o heresy-backuper
#include <cstdlib>
#include <getopt.h>
#include <error.h>
#include <cmath>
#include <sys/stat.h>
#include <climits>
#include <cstdio>
#include <cerrno>
#include <iostream>
#include <string>
#include <string_view>
#include <filesystem>
#include <ctime>
#include <fstream>
#include <optional>

#include <archive.h>
#include <archive_entry.h>

constexpr char version[] = "1.0.0";

enum {
  IGNORE_DAYS_OPTION = CHAR_MAX + 1,
  DEBUG_OPTION,
  HELP_OPTION,
  VERSION_OPTION
};

static struct option const long_options[] = {
  {"ignore-days", no_argument, nullptr, IGNORE_DAYS_OPTION},
  {"debug",       no_argument, nullptr, DEBUG_OPTION},
  {"help",        no_argument, nullptr, HELP_OPTION},
  {"version",     no_argument, nullptr, VERSION_OPTION},
  {nullptr, 0, nullptr, 0}
};

constexpr std::string_view output_hbar =
  "--------------------------------------------------------------------------------";
constexpr int maxAgeDays = 10;

bool ignore_days = false;
bool debug = false;

std::string get_current_date();
bool make_tar (const std::filesystem::path& source_directory,
               const std::filesystem::path& archive_path);
bool hasRecentBackup (const std::filesystem::path& directory);
std::optional<std::filesystem::path> findNewestBackup (const std::filesystem::path& directory);
static void check_directory(char const *dir);

[[noreturn]] static void
usage (int status)
{
  if (status != EXIT_SUCCESS) {
    std::fprintf(stderr, "Try '%s --help' for more information.\n",
                 program_invocation_name);
  }
  else {
    std::printf("Usage: %s [OPTION]... SOURCE DEST\n",
                program_invocation_name);
    std::fputs("Back up the SOURCE directory into a tar archive in DEST.\n"
               "\n",
               stdout);
    std::printf("      --ignore-days     ignore backup age of %d days and "
                "make a backup\n",
                maxAgeDays);
    std::fputs( "      --debug           print more information to the output\n"
                "      --help            display this help and exit\n"
                "      --version         output version information and exit\n",
                stdout);
  }

  std::exit(status);
}

int main (int argc, char** argv)
{
  int option_id;
  while ((option_id = getopt_long(argc, argv, "", long_options, nullptr)) != -1) {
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
      std::printf("heresy-backuper %s\n", version);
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

  std::filesystem::path source_directory = argv[optind];
  std::filesystem::path destination_directory = argv[optind + 1];

  if (debug) {
    std::cout << std::boolalpha;
    std::cout << output_hbar << '\n';
    std::cout << "app arguments:" << '\n';
    std::cout << "source directory: " << source_directory.string() << '\n';
    std::cout << "destination directory: " << destination_directory.string() << '\n';
    std::cout << "ignore max days between two backups: " << ignore_days << '\n';
    std::cout << "max age before the new backup (days): " << maxAgeDays << '\n';
    std::cout << "debug: " << debug << '\n';
    std::cout << output_hbar << '\n';
  }

  std::string current_date = get_current_date();
  if (debug) {
    std::cout << output_hbar << '\n';
    std::cout << "current date " << current_date << '\n';
    std::cout << output_hbar << '\n';
  }

  std::filesystem::path result_archive_path =
    destination_directory / (current_date + ".tar");
  if (debug) {
    std::cout << output_hbar << '\n';
    std::cout << "result archive path: " << result_archive_path.string() << '\n';
    std::cout << output_hbar << '\n';
  }

  if (hasRecentBackup(destination_directory) && !ignore_days) {
    std::filesystem::path newestBackup = findNewestBackup(destination_directory)
      .value();
    std::cout << "max age before the new backup (days): " << maxAgeDays << '\n';
    std::cout << "the last backup is fresh: " << newestBackup << '\n';

    return EXIT_SUCCESS;
  }
  
  return make_tar(source_directory, result_archive_path)
    ? EXIT_SUCCESS : EXIT_FAILURE;
}

std::string
get_current_date ()
{
  char result[11];

  std::time_t now = std::time(nullptr);
  std::tm* local_tm = std::localtime(&now);
  if (local_tm == nullptr) return {};
  if (std::strftime(result, sizeof result, "%Y-%m-%d", local_tm) == 0) return {};

  return result;
}

bool
make_tar (const std::filesystem::path& source_directory,
          const std::filesystem::path& archive_path)
{
  archive* out = archive_write_new();
  archive* disk = archive_read_disk_new();
  archive_write_set_format_pax_restricted(out);

  bool ok =
    archive_write_open_filename(out, archive_path.string().c_str()) == ARCHIVE_OK;
  if (!ok) std::cerr << archive_error_string(out) << '\n';

  std::error_code error_code;
  std::filesystem::recursive_directory_iterator iterator(source_directory,
                                                         error_code);
  std::filesystem::recursive_directory_iterator end;

  for (; ok && iterator != end; iterator.increment(error_code)) {
    // check that we are not trying to archive directory
    // where the archive will be stored
    std::error_code equivalent_error_code;
    if (std::filesystem::equivalent(iterator->path(),
                                    archive_path,
                                    equivalent_error_code)) {
      continue;
    }

    archive_entry* entry = archive_entry_new();
    archive_entry_copy_sourcepath(entry, iterator->path().string().c_str());
    archive_entry_set_pathname(entry,
                               std::filesystem::relative(iterator->path(), source_directory).generic_string().c_str());
    if (archive_read_disk_entry_from_file(disk, entry, -1, nullptr) < ARCHIVE_WARN) {
      std::cerr << archive_error_string(disk) << '\n';
      archive_entry_free(entry);
      ok = false;
      break;
    }

    // check the file can be opened
    std::ifstream in;
    if (archive_entry_filetype(entry) == AE_IFREG) {
      in.open(iterator->path(), std::ios::binary);
      if (!in) {
        std::cerr << "cannot open " << iterator->path() << '\n';
        archive_entry_free(entry);
        ok = false;
        break;
      }
    }

    if (archive_write_header(out, entry) != ARCHIVE_OK) {
      std::cerr << archive_error_string(out) << '\n';
      ok = false;
    } else {
      std::cout << "added: " << archive_entry_pathname(entry) << '\n';
      if (archive_entry_filetype(entry) == AE_IFREG) {
        char buffer[8192];
        while(ok && (in.read(buffer, sizeof buffer) || in.gcount() >0)) {
          if (archive_write_data(out,
                                 buffer,
                                 static_cast<size_t>(in.gcount())) < 0) {
            std::cerr << archive_error_string(out) << '\n';
            ok = false;
          }
        }
      }
    }
    archive_entry_free(entry);
  }
  if (error_code) {
    std::cerr << error_code.message() << '\n';
    ok = false;
  }

  archive_read_free(disk);
  if (archive_write_close(out) != ARCHIVE_OK) ok = false;
  archive_write_free(out);

  return ok;
}

static std::optional<std::time_t>
parseDate (const std::string& date_string)
{
  int year, month, day;

  if(date_string.size() != 10
     || std::sscanf(date_string.c_str(), "%4d-%2d-%2d", &year, &month, &day) !=3) {
    return std::nullopt;
  }

  std::tm tm{};
  tm.tm_year = year - 1900;
  tm.tm_mon  = month - 1;
  tm.tm_mday = day;
  tm.tm_hour = 12; // noon avoids DST edge cases
  tm.tm_isdst = -1;

  std::time_t time = std::mktime(&tm);
  if (time == -1 || tm.tm_mday != day || tm.tm_mon != month -1) {
    return std::nullopt;
  }

  return time;
}

bool
hasRecentBackup (const std::filesystem::path& directory)
{
  std::time_t now = std::time(nullptr);
  std::tm today = *std::localtime(&now);
  today.tm_hour = 12;
  today.tm_min = 0;
  today.tm_sec = 0;
  today.tm_isdst = -1;
  std::time_t todayNoon = std::mktime(&today);

  std::error_code error_code;
  for (const auto& entry : std::filesystem::directory_iterator(directory,
                                                               error_code)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".tar") {
      continue;
    }

    std::time_t date_time = parseDate(entry.path().stem().string())
      .value_or(0);
    if (!date_time) continue;

    constexpr double secondsPerDay = 24 * 60 * 60;
    long ageDays = std::lround(std::difftime(todayNoon, date_time) / secondsPerDay);
    if (ageDays >= 0 && ageDays < maxAgeDays) {
      return true;
    }
  }
  return false;
}

std::optional<std::filesystem::path>
findNewestBackup (const std::filesystem::path& directory)
{
  std::optional<std::filesystem::path> newest;
  std::string newestName;

  std::error_code error_code;
  for (const auto& entry : std::filesystem::directory_iterator(directory,
                                                               error_code)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".tar") {
      continue;
    }

    std::string name = entry.path().stem().string();
    if (!parseDate(name)) {
      continue;
    }

    if (!newest || name > newestName) {
      newest = entry.path();
      newestName = std::move(name);
    }
  }

  return newest;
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
