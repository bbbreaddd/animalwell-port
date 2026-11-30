#include "handheld_compiler.hpp"
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    for (const auto& arg : aw_handheld_compiler_arguments(argv[1]))
        std::cout << arg << '\0';
}
