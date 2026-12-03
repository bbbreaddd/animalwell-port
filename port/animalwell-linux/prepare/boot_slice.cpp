#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fs = std::filesystem;
namespace {
constexpr std::string_view prelude = "#include \"cpu.h\"\n#include \"funcs.h\"\n#include \"x86_estimates.h\"\n#include \"x86_semantics.h\"\n";

bool hex_digit(char ch) {
  return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
}

bool identifier_char(char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
         (ch >= '0' && ch <= '9') || ch == '_';
}

void collect_calls(std::string_view body, std::string_view prefix,
                   bool (*valid)(char), std::set<std::string> &calls) {
  for (auto at = body.find(prefix); at != body.npos; at = body.find(prefix, at + 2)) {
    const auto name = at + 2;
    auto end = name;
    while (end < body.size() && valid(body[end]))
      ++end;
    const bool word_boundary = !at || !identifier_char(body[at - 1]);
    if (end != name && body.substr(end, 3) == "(c)" &&
        (prefix == "F_" || word_boundary))
      calls.emplace(body.substr(name, end - name));
  }
}

void write_file(const fs::path &path, std::string_view text) {
  std::ofstream output(path);
  if (!(output << text))
    throw std::runtime_error("Cannot write " + path.string());
}
} // namespace

void generate_boot_slice(const fs::path &full, const fs::path &boot,
                         const fs::path &native_functions, const fs::path &cpu_header) {
  std::set<std::string> native, registry, references, imports;
  std::ifstream replacements(native_functions);
  for (std::string line; std::getline(replacements, line);)
    native.insert(line);
  if (!replacements.eof() || native.empty())
    throw std::runtime_error("Cannot read native function addresses");
  registry = native;

  if (!fs::create_directory(boot))
    throw std::runtime_error("Boot directory already exists");
  for (const auto &entry : fs::directory_iterator(full)) {
    const auto name = entry.path().filename().string();
    if (!name.starts_with("code_") || entry.path().extension() != ".c")
      continue;
    std::ifstream input(entry.path());
    if (!input)
      throw std::runtime_error("Cannot read " + entry.path().string());
    const std::string source{std::istreambuf_iterator<char>(input), {}};
    const std::string_view code = source;
    constexpr std::string_view start = "\nvoid F_";
    constexpr std::string_view signature = "(CPU *c) {";
    for (auto at = code.find(start); at != code.npos;) {
      const auto address_at = at + start.size();
      auto address_end = address_at;
      while (address_end < code.size() && hex_digit(code[address_end]))
        ++address_end;
      if (code.substr(address_end, signature.size()) != signature) {
        at = code.find(start, address_end);
        continue;
      }
      const auto close = code.find("\n}", address_end + signature.size());
      if (close == code.npos)
        throw std::runtime_error("Unterminated translated function");
      const std::string address(code.substr(address_at, address_end - address_at));
      if (std::stoull(address, nullptr, 16) < 0x140104df0 && !native.contains(address)) {
        if (!registry.insert(address).second)
          throw std::runtime_error("Duplicate translated function " + address);
        const auto body = code.substr(at + 1, close + 1 - at);
        write_file(boot / ("boot_" + address + ".c"), std::string(prelude) + std::string(body) + '\n');
        collect_calls(body, "F_", hex_digit, references);
        collect_calls(body, "I_", identifier_char, imports);
      }
      at = code.find(start, close + 2);
    }
  }

  if (registry == native)
    throw std::runtime_error("No translated game functions found");
  fs::copy_file(full / "funcs.h", boot / "funcs.h");
  fs::copy_file(full / "x86_estimates.h", boot / "x86_estimates.h");
  fs::copy_file(full / "x86_semantics.h", boot / "x86_semantics.h");
  fs::copy_file(cpu_header, boot / "cpu.h");

  std::string stubs = std::string(prelude) + "#include <stdio.h>\n#include <stdlib.h>\n";
  for (const auto &address : references) {
    if (!registry.contains(address))
      stubs += "void F_" + address + "(CPU *c){fprintf(stderr,\"Unimplemented game boundary 0x" +
               address + " (last function %#llx)\\n\",(unsigned long long)c->fn);exit(3);}\n";
  }
  for (const auto &name : imports)
    stubs += "void I_" + name + "(CPU *c){fprintf(stderr,\"Unimplemented Windows import I_" +
             name + " (last function %#llx)\\n\",(unsigned long long)c->fn);exit(3);}\n";
  write_file(boot / "unresolved.c", stubs);

  std::string dispatch = std::string(prelude) + "#include <stddef.h>\n"
      "struct BootFunction {uint64_t address;gfn function;};\n"
      "const struct BootFunction boot_functions[]={\n";
  for (const auto &address : registry)
    dispatch += "{0x" + address + "ull,F_" + address + "},\n";
  dispatch += "};\nconst size_t boot_function_count=sizeof(boot_functions)/sizeof(boot_functions[0]);\n";
  write_file(boot / "boot_dispatch.c", dispatch);
}
