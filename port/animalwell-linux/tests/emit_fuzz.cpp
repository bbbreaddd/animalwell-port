#include "translate.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    std::ifstream input(argv[1]);
    if (!input) throw std::runtime_error("Cannot open instruction manifest");
    std::filesystem::create_directories(argv[2]);
    unsigned index;
    std::string encoded;
    while (input >> index >> encoded) {
        try {
            if (encoded.size() % 2) throw std::runtime_error("Odd instruction byte count");
            aw::Bytes bytes;
            for (size_t i = 0; i < encoded.size(); i += 2)
                bytes.push_back(std::stoul(encoded.substr(i, 2), nullptr, 16));
            bytes.push_back(0xc3);
            auto code = aw::translate_instructions(bytes, 0x150000000ull + index * 64ull, true);
            if (code.find("bad_insn(") != std::string::npos)
                throw std::runtime_error("Emitter produced an instruction trap");
            std::ofstream output(std::filesystem::path(argv[2]) / ("case_" + std::to_string(index) + ".c"));
            output << "#include \"cpu.h\"\n#include \"x86_estimates.h\"\n#include \"x86_semantics.h\"\nextern uint64_t fuzz_flags;\n" << code;
            if (!output) throw std::runtime_error("Cannot write instruction translation");
            std::cout << index << "\tok\n";
        } catch (const std::exception& e) {
            std::cout << index << "\terror\t" << e.what() << '\n';
        }
    }
    if (!input.eof()) throw std::runtime_error("Invalid instruction manifest");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
