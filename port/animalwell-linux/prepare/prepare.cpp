#include "assets.hpp"
#include <chrono>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <sys/file.h>
#include <unistd.h>
namespace fs = std::filesystem;
int main(int argc, char **argv) {
  const bool shaders_only = argc == 4 && std::string_view(argv[3]) == "--shaders-only";
  if (argc != 3 && !shaders_only) {
    std::cerr << "Usage: aw-prepare EXE CACHE_ROOT [--shaders-only]\n";
    return 2;
  }
  try {
    const auto start = std::chrono::steady_clock::now();
    auto exe = aw::read_executable(argv[1]);
    fs::path root = argv[2];
    if (shaders_only) {
#if AW_SHADERS
      if (!fs::create_directory(root))
        throw std::runtime_error("Shader output directory already exists");
      try {
        const auto assets = aw::extract_assets(exe, true);
        aw::translate_shaders(assets, root, false);
        std::string digests;
        for (unsigned id = 543; id <= 587; ++id)
          digests += aw::sha256(assets.at(id).bytes) + '\n';
        aw::write(root / "shader-digests.txt",
                  {reinterpret_cast<const uint8_t *>(digests.data()), digests.size()});
      } catch (...) {
        std::error_code error;
        fs::remove_all(root, error);
        throw;
      }
      return 0;
#else
      throw std::runtime_error("This build has no shader converter");
#endif
    }
    fs::create_directories(root);
    int fd = open((root / "prepare.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC,
                  0600);
    if (fd < 0)
      throw std::runtime_error("Cannot open preparation lock");
    struct Lock {
      int fd;
      ~Lock() { close(fd); }
    } lock{fd};
    if (flock(fd, LOCK_EX | LOCK_NB) < 0)
      throw std::runtime_error("Another preparation is running");
    const auto assets = aw::extract_assets(exe);
    const std::string version = std::string(aw::supported_sha) +
                                (AW_SHADERS ? "-v5-gles310" : "-v4-assets");
    fs::path final = root / version;
    std::string expected = "animalwell-cache " + version + "\n";
    size_t bytes = 0;
    for (size_t i = 0; i < assets.size(); ++i) {
      auto &a = assets[i];
      expected += std::to_string(i) + ".bin " + std::to_string(a.bytes.size()) +
                  " " + aw::sha256(a.bytes) + "\n";
      bytes += a.bytes.size();
    }
    if (fs::exists(final)) {
      auto m = aw::read(final / "manifest.txt");
      std::string manifest(m.begin(), m.end());
      if (!manifest.starts_with(expected))
        throw std::runtime_error(
            "Cache manifest mismatch; remove invalid cache directory");
      std::istringstream entries(manifest.substr(manifest.find('\n') + 1));
      std::string name, digest;
      size_t size, files = 0;
      while (entries >> name >> size >> digest) {
        auto filename = fs::path(name);
        if (filename.filename() != filename || filename.is_absolute() ||
            digest.size() != 64)
          throw std::runtime_error("Invalid cache entry");
        auto data = aw::read(final / filename);
        if (data.size() != size || aw::sha256(data) != digest)
          throw std::runtime_error("Cache integrity failure: " + name);
        ++files;
      }
      if (files != (AW_SHADERS ? 814 : 676) || !entries.eof())
        throw std::runtime_error("Incomplete cache manifest");
      std::cout << "cache=reused path=" << final << " assets=676 seconds="
                << std::chrono::duration<double>(
                       std::chrono::steady_clock::now() - start)
                       .count()
                << '\n';
      return 0;
    }
    for (const auto &entry : fs::directory_iterator(root)) {
      if (entry.path().filename().string().starts_with(version + ".staging-")) {
        fs::remove_all(entry.path());
        std::cerr << "Recovered interrupted preparation; rebuilding cache\n";
      }
    }
    fs::path stage = root / (version + ".staging-" + std::to_string(getpid()));
    if (!fs::create_directory(stage))
      throw std::runtime_error("Staging directory already exists");
    struct Stage {
      fs::path p;
      ~Stage() {
        std::error_code e;
        fs::remove_all(p, e);
      }
    } cleanup{stage};
    for (size_t i = 0; i < assets.size(); ++i)
      aw::write(stage / (std::to_string(i) + ".bin"), assets[i].bytes);
#if AW_SHADERS
    aw::translate_shaders(assets, stage);
    for (int id = 543; id <= 628; ++id) {
      if (id > 587 && id != 628)
        continue;
      for (const auto *ext : {".glsl", ".spv", ".bindings"}) {
        std::string name = std::to_string(id) + ext;
        auto data = aw::read(stage / name);
        expected += name + " " + std::to_string(data.size()) + " " +
                    aw::sha256(data) + "\n";
      }
    }
#endif
    aw::write(
        stage / "manifest.txt",
        {reinterpret_cast<const uint8_t *>(expected.data()), expected.size()});
    fs::rename(stage, final);
    std::cout << "cache=prepared path=" << final
              << " assets=676 decoded_bytes=" << bytes << " seconds="
              << std::chrono::duration<double>(
                     std::chrono::steady_clock::now() - start)
                     .count()
              << '\n';
  } catch (const std::exception &e) {
    std::cerr << "Preparation failed: " << e.what() << '\n';
    return 1;
  }
}
