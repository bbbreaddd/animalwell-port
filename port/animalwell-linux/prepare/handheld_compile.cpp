#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <elf.h>
#include <filesystem>
#include "handheld_compiler.hpp"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <spawn.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

extern char **environ;
namespace fs = std::filesystem;
using Args = std::vector<std::string>;

void generate_boot_slice(const fs::path &full, const fs::path &boot,
                         const fs::path &native_functions, const fs::path &cpu_header);

static void run(Args args) {
  std::vector<char *> argv;
  for (auto &arg : args)
    argv.push_back(arg.data());
  argv.push_back(nullptr);

  pid_t child;
  int error = posix_spawn(&child, argv.front(), nullptr, nullptr, argv.data(), environ);
  if (error)
    throw std::system_error(error, std::generic_category(), args.front());
  int status;
  while (waitpid(child, &status, 0) < 0) {
    if (errno != EINTR)
      throw std::system_error(errno, std::generic_category(), "waitpid");
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status))
    throw std::runtime_error(args.back() + ": tool failed");
}

static fs::path system_library_directory(std::string_view name) {
  // Honor firmware-specific libraries before conventional ARM64 paths.
  std::vector<fs::path> directories;
  if (const char *value = std::getenv("LD_LIBRARY_PATH")) {
    std::string_view paths(value);
    while (!paths.empty()) {
      const auto end = paths.find(':');
      fs::path directory(paths.substr(0, end));
      if (directory.is_absolute())
        directories.push_back(std::move(directory));
      if (end == std::string_view::npos)
        break;
      paths.remove_prefix(end + 1);
    }
  }
  for (const char *directory : {"/lib/aarch64-linux-gnu", "/usr/lib/aarch64-linux-gnu",
                                "/lib64", "/usr/lib64", "/lib", "/usr/lib",
                                "/usr/local/lib/aarch64-linux-gnu", "/usr/local/lib"})
    directories.emplace_back(directory);
  for (const auto &directory : directories) {
    auto path = directory / name;
    std::ifstream input(path, std::ios::binary);
    Elf64_Ehdr header{};
    if (input.read(reinterpret_cast<char *>(&header), sizeof header) &&
        std::string_view(reinterpret_cast<const char *>(header.e_ident), SELFMAG) == ELFMAG &&
        header.e_ident[EI_CLASS] == ELFCLASS64 && header.e_ident[EI_DATA] == ELFDATA2LSB &&
        header.e_machine == EM_AARCH64 && header.e_type == ET_DYN)
      return directory;
  }
  throw std::runtime_error("Firmware library not found: " + std::string(name));
}

struct Unit {
  fs::path source;
  fs::path object;
  bool heavy;
};

static bool can_overlap_compilation() {
  if (std::thread::hardware_concurrency() < 4)
    return false;
  std::ifstream meminfo("/proc/meminfo");
  for (std::string line; std::getline(meminfo, line);) {
    if (line.starts_with("MemAvailable:")) {
      std::istringstream entry(line);
      std::string name;
      std::uint64_t available_kib = 0;
      entry >> name >> available_kib;
      return available_kib >= 640 * 1024;
    }
  }
  return false;
}

int main(int argc, char **argv) {
  const bool slice_only = argc == 6 && std::string_view(argv[1]) == "--slice";
  if (argc != 3 && !slice_only) {
    std::cerr << "Usage: aw-compile KIT WORK\n"
                 "       aw-compile --slice TRANSLATED BOOT NATIVE_FUNCTIONS CPU_HEADER\n";
    return 2;
  }
  try {
    if (slice_only) {
      generate_boot_slice(argv[2], argv[3], argv[4], argv[5]);
      return 0;
    }
    const auto start = std::chrono::steady_clock::now();
    const auto kit = fs::absolute(argv[1]);
    const auto work = fs::absolute(argv[2]);
    generate_boot_slice(work / "translated", work / "boot",
                        kit / "native-functions.txt", kit / "cpu.h");
    const auto output = work / "objects";
    if (!fs::create_directory(output))
      throw std::runtime_error("Object directory already exists");

    Args link;
    std::unordered_set<std::string> wrapped;
    std::ifstream arguments(kit / "link/args");
    for (std::string arg; std::getline(arguments, arg);) {
      if (arg.starts_with("system:")) {
        const auto name = arg.substr(7);
        const auto directory = system_library_directory(name).string();
        link.push_back("-L" + directory);
        // Some firmware exposes GLES through a forwarding library whose
        // entry points are defined by a vendor library in its dependencies.
        if (name == "libGLESv2.so.2") {
          link.insert(link.end(), {"-rpath-link", directory,
                                   "--copy-dt-needed-entries", "-l:" + name,
                                   "--no-copy-dt-needed-entries"});
        } else {
          link.push_back("-l:" + name);
        }
      } else {
        link.push_back(arg);
      }
      if (arg.starts_with("--wrap=F_"))
        wrapped.insert("boot_" + arg.substr(9) + ".c");
    }
    if (!arguments.eof() || link.empty())
      throw std::runtime_error("Cannot read linker arguments");

    auto object_path = [&output](const fs::path &source) {
      return output / (source.filename().string() + ".o");
    };
    std::vector<std::pair<fs::path, std::uintmax_t>> sources;
    for (const auto &entry : fs::directory_iterator(work / "boot")) {
      const auto name = entry.path().filename().string();
      if (name == "unresolved.c" || (name.starts_with("boot_") && entry.path().extension() == ".c"))
        sources.emplace_back(entry.path(), entry.file_size());
    }
    std::sort(sources.begin(), sources.end(), [](const auto &left, const auto &right) {
      if (left.second != right.second)
        return left.second > right.second;
      return left.first < right.first;
    });

    std::unordered_map<std::string, std::string> replacements;
    std::vector<Unit> units;
    std::vector<fs::path> batch;
    std::uintmax_t batch_size = 0;
    auto add_unit = [&](const std::vector<fs::path> &paths, bool heavy) {
      auto source = paths.front();
      if (paths.size() > 1) {
        source = output / ("unit" + std::to_string(units.size()) + ".c");
        std::ofstream group(source);
        for (const auto &path : paths)
          group << "#include " << std::quoted("../boot/" + path.filename().string()) << '\n';
        if (!group)
          throw std::runtime_error("Cannot write compilation unit");
      }
      auto object = object_path(source);
      units.push_back({source, object, heavy});
      for (const auto &path : paths)
        replacements.emplace(path.filename().string() + ".o", object.string());
    };
    auto flush_batch = [&] {
      if (!batch.empty())
        add_unit(batch, false);
      batch.clear();
      batch_size = 0;
    };
    for (const auto &[path, size] : sources) {
      const auto name = path.filename().string();
      if (size >= 110000 || wrapped.contains(name) || name == "unresolved.c") {
        add_unit({path}, size >= 300000);
      } else {
        if (batch_size + size > 110000 || batch.size() >= 48)
          flush_batch();
        batch.push_back(path);
        batch_size += size;
      }
    }
    flush_batch();

    std::unordered_set<std::string> placed;
    Args linker_args;
    for (const auto &arg : link) {
      const auto name = fs::path(arg).filename().string();
      if (auto replacement = replacements.find(name); replacement != replacements.end()) {
        if (placed.insert(replacement->second).second)
          linker_args.push_back(replacement->second);
      } else {
        linker_args.push_back(arg);
      }
    }
    for (const auto &[name, replacement] : replacements)
      if (!placed.contains(replacement))
        throw std::runtime_error("Missing linker argument for " + name);
    auto out = std::find(linker_args.begin(), linker_args.end(), "-o");
    if (out == linker_args.end() || ++out == linker_args.end())
      throw std::runtime_error("Missing linker output");
    *out = work / "aw-boot";

    fs::current_path(kit);
    const auto tools = kit / "toolchain";
    const Args loader{(tools / "lib/ld-musl-aarch64.so.1").string(), "--library-path",
                      (tools / "lib").string()};
    Args clang = loader;
    const auto compiler = aw_handheld_compiler_arguments(tools);
    clang.insert(clang.end(), compiler.begin(), compiler.end());
    // Every translated unit shares these declarations and instruction helpers.
    const auto prelude = work / "boot/compile-prelude.h";
    {
      std::ofstream header(prelude);
      if (!(header << "#include \"cpu.h\"\n#include \"funcs.h\"\n"
                      "#include \"x86_estimates.h\"\n#include \"x86_semantics.h\"\n"))
        throw std::runtime_error("Cannot write compiler prelude");
    }
    const auto pch = output / "compile-prelude.pch";
    auto precompile = clang;
    *std::find(precompile.begin(), precompile.end(), "-emit-obj") = "-emit-pch";
    precompile.insert(precompile.end(), {"-x", "c-header", "-o", pch.string(), prelude.string()});
    run(std::move(precompile));
    clang.insert(clang.end(), {"-include-pch", pch.string()});
    std::cout << "Compiling " << sources.size() << " files in " << units.size() << " units\n" << std::flush;
    const auto progress_interval = std::max<std::size_t>(1, units.size() / 10);
    std::atomic_size_t completed = 0;
    std::vector<const Unit *> heavy, light;
    for (const auto &unit : units)
      (unit.heavy ? heavy : light).push_back(&unit);
    std::atomic_size_t next_heavy = 0, next_light = 0;
    std::atomic_bool failed = false;
    const auto compile = [&](const auto &pending, auto &next) {
      std::size_t index;
      while (!failed && (index = next++) < pending.size()) {
        const auto &unit = *pending[index];
        auto command = clang;
        command.insert(command.end(), {"-o", unit.object.string(), unit.source.string()});
        try {
          run(std::move(command));
          const auto count = ++completed;
          if (count == units.size() || count % progress_interval == 0)
            std::cout << count << '/' << units.size() << " units compiled\n" << std::flush;
        } catch (const std::exception &error) {
          failed = true;
          std::cerr << error.what() << '\n';
        }
      }
    };
    const bool overlap = can_overlap_compilation();
    {
      std::vector<std::jthread> workers;
      for (unsigned i = 0; i < 2; ++i) {
        workers.emplace_back([&] {
          compile(heavy, next_heavy);
          if (overlap)
            compile(light, next_light);
        });
      }
      if (overlap) {
        // Keep the two-worker limit for large units while compiling small units.
        for (unsigned i = 0; i < 2; ++i)
          workers.emplace_back([&] { compile(light, next_light); });
      }
    }
    if (!overlap && !failed) {
      std::vector<std::jthread> workers;
      for (unsigned i = 0; i < 3; ++i)
        workers.emplace_back([&] { compile(light, next_light); });
    }
    if (failed)
      return 1;
    Args linker = loader;
    std::cout << "Linking the game executable\n" << std::flush;
    linker.push_back((tools / "bin/ld.bfd").string());
    linker.insert(linker.end(), linker_args.begin(), linker_args.end());
    run(std::move(linker));
    std::cout << "Compile and link succeeded in "
              << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()
              << "s\n";
  } catch (const std::exception &error) {
    std::cerr << "Build failed: " << error.what() << '\n';
    return 1;
  }
}
