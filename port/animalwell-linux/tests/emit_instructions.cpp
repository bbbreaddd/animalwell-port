#include "translate.hpp"
#include <fstream>
#include <iostream>

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    std::ofstream out(argv[1]);
    out << "#include \"cpu.h\"\n#include \"x86_estimates.h\"\n#include \"x86_semantics.h\"\n";
    const aw::Bytes opcodes[]{
        {0x0f,0x57}, {0x66,0x0f,0x57}, {0x66,0x0f,0xef},
        {0x0f,0x55}, {0x66,0x0f,0x55}, {0x66,0x0f,0xdf},
        {0xf3,0x0f,0x52}, {0xf3,0x0f,0x53}, {0x0f,0x53}
    };
    out << "typedef void (*instruction_fn)(CPU*);\n";
    unsigned index = 0;
    for (auto opcode : opcodes) {
        // xmm0,xmm1; xmm0,[rdx]; xmm0,xmm0.
        for (auto operand : {0xc1, 0x02, 0xc0}) {
            auto bytes = opcode;
            bytes.push_back(operand);
            bytes.push_back(0xc3);
            out << aw::translate_instructions(bytes, 0x1000 + index++ * 16);
        }
    }
    out << "instruction_fn instruction_functions[] = {\n";
    for (unsigned i = 0; i < index; ++i)
        out << "F_" << std::hex << 0x1000 + i * 16 << ",\n";
    out << "};\n";
    const aw::Bytes edges[]{
        {0xd3,0xe0}, {0xd3,0xe8}, {0xd3,0xf8}, {0xd3,0xc0},
        {0xd2,0xfc}, {0xd2,0xc0}, {0xd1,0xd8}, {0x0f,0xbc,0xc2},
        {0x0f,0xbd,0xc2}, {0xf3,0xa4}, {0xf3,0x66,0xab},
        {0xf0,0x0f,0xc1,0x02}, {0xf2,0x0f,0x11,0x02}, {0x0f,0xc1,0x00}
    };
    out << "uint64_t fuzz_flags;\n";
    index = 0;
    for (auto bytes : edges) {
        bytes.push_back(0xc3);
        out << aw::translate_instructions(bytes, 0x2000 + index++ * 16, true);
    }
    out << "instruction_fn instruction_edge_functions[] = {\n";
    for (unsigned i=0; i<index; ++i) out << "F_" << std::hex << 0x2000 + i * 16 << ",\n";
    out << "};\n";
    if (!out) throw std::runtime_error("Cannot write synthetic translations");
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
