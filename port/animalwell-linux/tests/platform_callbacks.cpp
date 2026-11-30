#include "game_platform.hpp"
#include "cpu.h"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

static void require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}

int main() {
  auto directory = std::filesystem::temp_directory_path() /
                   ("aw-platform-callbacks-" + std::to_string(getpid()));
  struct Cleanup {
    std::filesystem::path directory;
    ~Cleanup() {
      aw_platform_shutdown();
      std::error_code error;
      std::filesystem::remove_all(directory, error);
    }
  } cleanup{directory};
  try {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    require(aw_platform_init(directory.c_str()), "Platform initialization");
    std::array<uint64_t, 16> stack{};
    CPU cpu{};
    cpu.rsp = reinterpret_cast<uintptr_t>(stack.data());
    auto call = [&](size_t offset) {
      require(aw_platform_call(&cpu, offset), "Callback unhandled");
      require(cpu.rsp == reinterpret_cast<uintptr_t>(stack.data()),
              "Platform callback adjusted dispatcher-owned stack");
    };
    call(0x28);
    require(cpu.rax == 0, "Speech service should be absent");
    std::array<uint8_t, 32> untouched{};
    untouched.fill(0xa5);
    cpu.rcx = reinterpret_cast<uintptr_t>(untouched.data());
    cpu.rdx = untouched.size();
    call(0x20);
    require(cpu.rax == 1, "Absent-service speech submission completion");
    call(0x268);
    require(cpu.rax == 0, "Diagnostic status callback result");
    cpu.rax = 0x12345678;
    call(0x290);
    call(0x298);
    require(cpu.rax == 0x12345678 &&
                std::all_of(untouched.begin(), untouched.end(),
                            [](auto value) { return value == 0xa5; }),
            "Absent UserStats callbacks modified arguments or buffer");

    std::array<uint8_t, 32> save{};
    save.fill(0x7b);
    cpu.rcx = reinterpret_cast<uintptr_t>(save.data() + 8);
    cpu.rdx = 16;
    call(0x140);
    require(std::filesystem::is_regular_file(directory / "animalwell.sav"),
            "Save write failed");
    std::array<uint8_t, 32> loaded{};
    loaded.fill(0xa5);
    cpu.rcx = reinterpret_cast<uintptr_t>(loaded.data() + 8);
    cpu.rdx = 16;
    call(0x148);
    for (size_t i = 0; i < loaded.size(); ++i)
      require(loaded[i] == (i >= 8 && i < 24 ? 0x7b : 0xa5),
              "Save read changed contents or output guards");
    cpu.rcx = reinterpret_cast<uintptr_t>(save.data() + 8);
    cpu.rdx = 0xabc000000010ull;
    call(0x150);
    require(!std::filesystem::exists(directory / "animalwell.sav"),
            "Save delete failed");
    for (size_t i = 0; i < save.size(); ++i)
      require(save[i] == (i >= 8 && i < 24 ? 0 : 0x7b),
              "Delete did not clear exactly the supplied Win32-sized buffer");
    save.fill(0x5c);
    call(0x150);
    require(std::all_of(save.begin(), save.end(),
                        [](auto value) { return value == 0x5c; }),
            "Missing-file delete changed memory");

    std::filesystem::create_directory(directory / "animalwell.sav");
    call(0x150);
    require(std::filesystem::is_directory(directory / "animalwell.sav"),
            "Delete removed an empty directory");
    require(std::all_of(save.begin(), save.end(),
                        [](auto value) { return value == 0x5c; }),
            "Directory-delete failure changed memory");
    std::ofstream(directory / "animalwell.sav" / "blocker") << "test";
    call(0x150);
    require(std::all_of(save.begin(), save.end(),
                        [](auto value) { return value == 0x5c; }),
            "Failed delete changed memory");
    require(std::filesystem::is_regular_file(directory / "animalwell.sav" / "blocker"),
            "Failed delete changed existing contents");
    std::filesystem::remove_all(directory / "animalwell.sav");
    loaded.fill(0xa5);
    cpu.rcx = reinterpret_cast<uintptr_t>(loaded.data() + 8);
    cpu.rdx = 16;
    call(0x148);
    require(std::filesystem::file_size(directory / "animalwell.sav") == 0,
            "Missing save read did not match OPEN_ALWAYS");
    require(std::all_of(loaded.begin(), loaded.end(), [](auto byte) { return byte == 0xa5; }),
            "Empty save read modified memory");
    { std::ofstream file(directory / "animalwell.sav", std::ios::binary); file << "abc"; }
    call(0x148);
    for (size_t i = 0; i < loaded.size(); ++i)
      require(loaded[i] == (i >= 8 && i < 11 ? uint8_t("abc"[i-8]) : 0xa5),
              "Short save read changed unread bytes or guards");
    std::cout << "PASS: speech/diagnostic/UserStats absence semantics, save-delete memory and failure behavior\n";
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
