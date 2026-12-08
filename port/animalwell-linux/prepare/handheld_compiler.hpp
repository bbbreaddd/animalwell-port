#pragma once
#include <filesystem>
#include <string>
#include <vector>

inline std::vector<std::string> aw_handheld_compiler_arguments(const std::filesystem::path& tools) {
    return {(tools / "bin/clang-17").string(), "-cc1", "-triple",
        "aarch64-unknown-linux-gnu", "-emit-obj", "-disable-free", "-clear-ast-before-backend",
        "-disable-llvm-verifier", "-discard-value-names", "-w", "-ffp-contract=off",
        "-mrelocation-model", "pic", "-pic-level", "2", "-pic-is-pie", "-fgnuc-version=4.2.1",
        "-target-feature", "+v8a", "-target-feature", "+fp-armv8", "-target-feature", "+neon",
        "-fno-signed-char", "-D", "NDEBUG", "-D", "_REENTRANT",
        "-internal-isystem", (tools / "include").string(), "-internal-isystem",
        (tools / "include/system").string(), AW_TRANSLATED_OPTIMIZATION};
}
