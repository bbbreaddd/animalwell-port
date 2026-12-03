#include "assets.hpp"
#include "translate.hpp"
#include <capstone/capstone.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <set>
#include <stdexcept>

namespace {
struct Section { uint64_t address, size, offset; };

struct Decoder {
  csh handle{};
  cs_insn* instruction{};
  Decoder() {
    if (cs_open(CS_ARCH_X86, CS_MODE_64, &handle) != CS_ERR_OK)
      throw std::runtime_error("Cannot initialize Capstone");
    cs_option(handle, CS_OPT_DETAIL, CS_OPT_ON);
    instruction = cs_malloc(handle);
  }
  ~Decoder() {
    if (instruction) cs_free(instruction, 1);
    cs_close(&handle);
  }
};

std::string hex(uint64_t value) {
  std::ostringstream result;
  result << std::hex << value;
  return result.str();
}

std::string emit(Decoder& decoder, const Section& section, const aw::Bytes& bytes,
                 uint64_t address, uint64_t end, const std::set<uint64_t>& functions,
                 const std::set<uint64_t>& special_calls,
                 const std::map<uint64_t, std::string>& imports,
                 const std::map<uint64_t, std::vector<uint64_t>>& jumps,
                 bool instrument_flags = false) {
  if (!decoder.instruction || address < section.address || end <= address ||
      end - section.address > section.size)
    throw std::runtime_error("Invalid code range");
  std::map<uint64_t, std::string> operations;
  std::vector<uint64_t> pending{address};
  const auto register_slot = [](unsigned id) -> std::pair<std::string, unsigned> {
    static const unsigned ids[][5] = {
      {X86_REG_RAX,X86_REG_EAX,X86_REG_AX,X86_REG_AL,X86_REG_AH},
      {X86_REG_RBX,X86_REG_EBX,X86_REG_BX,X86_REG_BL,X86_REG_BH},
      {X86_REG_RCX,X86_REG_ECX,X86_REG_CX,X86_REG_CL,X86_REG_CH},
      {X86_REG_RDX,X86_REG_EDX,X86_REG_DX,X86_REG_DL,X86_REG_DH},
      {X86_REG_RSI,X86_REG_ESI,X86_REG_SI,X86_REG_SIL,0},
      {X86_REG_RDI,X86_REG_EDI,X86_REG_DI,X86_REG_DIL,0},
      {X86_REG_RSP,X86_REG_ESP,X86_REG_SP,X86_REG_SPL,0},
      {X86_REG_RBP,X86_REG_EBP,X86_REG_BP,X86_REG_BPL,0},
      {X86_REG_R8,X86_REG_R8D,X86_REG_R8W,X86_REG_R8B,0},
      {X86_REG_R9,X86_REG_R9D,X86_REG_R9W,X86_REG_R9B,0},
      {X86_REG_R10,X86_REG_R10D,X86_REG_R10W,X86_REG_R10B,0},
      {X86_REG_R11,X86_REG_R11D,X86_REG_R11W,X86_REG_R11B,0},
      {X86_REG_R12,X86_REG_R12D,X86_REG_R12W,X86_REG_R12B,0},
      {X86_REG_R13,X86_REG_R13D,X86_REG_R13W,X86_REG_R13B,0},
      {X86_REG_R14,X86_REG_R14D,X86_REG_R14W,X86_REG_R14B,0},
      {X86_REG_R15,X86_REG_R15D,X86_REG_R15W,X86_REG_R15B,0},
    };
    static const char* names[] = {"rax","rbx","rcx","rdx","rsi","rdi","rsp","rbp",
                                  "r8","r9","r10","r11","r12","r13","r14","r15"};
    for (unsigned i = 0; i < 16; ++i)
      for (unsigned j = 0; j < 5; ++j)
        if (id && ids[i][j] == id) return {"c->" + std::string(names[i]), j == 4 ? 8 : 0};
    throw std::runtime_error("Unsupported register");
  };
  const auto type = [](unsigned width) {
    if (width != 1 && width != 2 && width != 4 && width != 8)
      throw std::runtime_error("Unsupported operand width");
    return "int" + std::to_string(width * 8) + "_t";
  };
  while (!pending.empty()) {
    const auto pc = pending.back();
    pending.pop_back();
    if (pc < address || pc >= end)
      throw std::runtime_error("Jump leaves function");
    if (operations.contains(pc)) continue;
    const auto* cursor = bytes.data() + section.offset + pc - section.address;
    auto remaining = static_cast<std::size_t>(end - pc);
    auto next = pc;
    if (!cs_disasm_iter(decoder.handle, &cursor, &remaining, &next, decoder.instruction))
      throw std::runtime_error("Cannot decode " + hex(pc));
    const auto& ins = *decoder.instruction;
    const auto& x86 = ins.detail->x86;
    const auto literal = [](uint64_t value) { return "0x" + hex(value) + "ull"; };
    const auto effective_address = [&](const cs_x86_op& operand) {
      if (operand.type != X86_OP_MEM || (operand.mem.segment && operand.mem.segment != X86_REG_GS && operand.mem.segment != X86_REG_CS && operand.mem.segment != X86_REG_DS && operand.mem.segment != X86_REG_SS && operand.mem.segment != X86_REG_ES) || (x86.addr_size != 8 && x86.addr_size != 4))
        throw std::runtime_error("Unsupported addressing");
      const auto& mem = operand.mem;
      auto value = literal(mem.disp);
      if (mem.base == X86_REG_RIP || mem.base == X86_REG_EIP) value += " + " + literal(next);
      else if (mem.base) value += " + " + register_slot(mem.base).first;
      if (mem.index) value += " + " + register_slot(mem.index).first + " * " + std::to_string(mem.scale);
      if (x86.addr_size == 4) value = "(uint32_t)(" + value + ")";
      if (mem.segment == X86_REG_GS) value = "c->gsbase + " + value;
      return "(" + value + ")";
    };
    const auto read = [&](const cs_x86_op& operand) -> std::string {
      if (operand.type == X86_OP_IMM) return literal(operand.imm);
      if (operand.type == X86_OP_MEM)
        return "rd" + std::to_string(operand.size * 8) + "(" + effective_address(operand) + ")";
      if (operand.type != X86_OP_REG) throw std::runtime_error("Unsupported source");
      const auto [reg, shift] = register_slot(operand.reg);
      return "(u" + type(operand.size) + ")(" + reg + " >> " + std::to_string(shift) + ")";
    };
    const auto write = [&](const cs_x86_op& dest, const std::string& value) -> std::string {
      const auto cast = "(u" + type(dest.size) + ")(" + value + ")";
      if (dest.type == X86_OP_MEM)
        return "wr" + std::to_string(dest.size * 8) + "(" + effective_address(dest) + ", " + cast + "); ";
      if (dest.type != X86_OP_REG) throw std::runtime_error("Unsupported destination");
      const auto [reg, shift] = register_slot(dest.reg);
      if (dest.size >= 4) return reg + " = " + cast + "; ";
      const auto mask = ((uint64_t{1} << (dest.size * 8)) - 1) << shift;
      return reg + " = (" + reg + " & ~" + literal(mask) + ") | ((uint64_t)"
                 + cast + " << " + std::to_string(shift) + "); ";
    };
    const auto jump_condition = [](unsigned opcode) -> const char* {
      switch (opcode) {
        case X86_INS_JA: return "!cf && !zf";
        case X86_INS_JAE: return "!cf";
        case X86_INS_JB: return "cf";
        case X86_INS_JBE: return "cf || zf";
        case X86_INS_JE: return "zf";
        case X86_INS_JG: return "!zf && sf == of";
        case X86_INS_JGE: return "sf == of";
        case X86_INS_JL: return "sf != of";
        case X86_INS_JLE: return "zf || sf != of";
        case X86_INS_JNE: return "!zf";
        case X86_INS_JNO: return "!of";
        case X86_INS_JNP: return "!pf";
        case X86_INS_JNS: return "!sf";
        case X86_INS_JO: return "of";
        case X86_INS_JP: return "pf";
        case X86_INS_JS: return "sf";
        case X86_INS_JRCXZ: return "c->rcx == 0";
        case X86_INS_JECXZ: return "(uint32_t)c->rcx == 0";
        default: return nullptr;
      }
    };
    const auto is_xmm = [](const cs_x86_op& op) {
      return op.type == X86_OP_REG && op.reg >= X86_REG_XMM0 && op.reg <= X86_REG_XMM15;
    };
    const auto xmm = [&](const cs_x86_op& op) {
      if (!is_xmm(op)) throw std::runtime_error("Expected XMM register");
      return "c->xmm[" + std::to_string(op.reg - X86_REG_XMM0) + "]";
    };
    const auto read_xmm = [&](const cs_x86_op& op) {
      if (is_xmm(op)) return xmm(op);
      return "rdx(" + effective_address(op) + ")";
    };
    const auto scalar = [&](const cs_x86_op& operand, bool single) {
      if (is_xmm(operand)) return xmm(operand) + (single ? ".f[0]" : ".d[0]");
      return std::string(single ? "rdf(" : "rdd(") + effective_address(operand) + ")";
    };
    std::string code;
    const std::string_view name(ins.mnemonic);
    const auto instruction_id = name.starts_with("cmp") && name.ends_with("ss")
                                ? static_cast<unsigned>(X86_INS_CMPSS) : name == "cmpltps"
                                ? static_cast<unsigned>(X86_INS_CMPPS) : ins.id;
    auto string_name = name;
    const bool repeated = string_name.starts_with("rep");
    if (repeated) string_name.remove_prefix(string_name.find(' ') + 1);
    const bool string_instruction = (string_name.starts_with("movs") || string_name.starts_with("stos") || string_name.starts_with("cmps"))
        && string_name.size() == 5 && std::string_view("bwdq").find(string_name.back()) != std::string_view::npos
        && x86.op_count && std::none_of(x86.operands, x86.operands + x86.op_count, is_xmm);
    if (string_instruction) {
      if (x86.addr_size != 8) throw std::runtime_error("Unsupported string address size");
      const unsigned width = string_name.back() == 'b' ? 1 : string_name.back() == 'w' ? 2 : string_name.back() == 'd' ? 4 : 8;
      const auto bits = std::to_string(width * 8);
      const auto step = std::to_string(width);
      const std::string kind = "uint" + bits + "_t";
      code = repeated ? "while (c->rcx) { " : "{ ";
      if (string_name.starts_with("movs"))
        code += "wr" + bits + "(c->rdi, rd" + bits + "(c->rsi)); c->rsi += " + step + "; ";
      else if (string_name.starts_with("stos"))
        code += "wr" + bits + "(c->rdi, (" + kind + ")c->rax); ";
      else
        code += kind + " a = rd" + bits + "(c->rsi), b = rd" + bits + "(c->rdi), r = a - b; "
              + "cf = a < b; of = !!((a ^ b) & (a ^ r) & " + literal(uint64_t{1} << (width*8-1))
              + "); zf = r == 0; sf = r >> " + std::to_string(width*8-1) + "; pf = parity8((uint8_t)r); c->rsi += " + step + "; ";
      code += "c->rdi += " + step + "; ";
      if (repeated) {
        code += "--c->rcx; ";
        if (string_name.starts_with("cmps")) code += name.starts_with("repne") ? "if (zf) break; " : "if (!zf) break; ";
      }
      code += "} ";
      operations.emplace(pc, code + "goto L_" + hex(next) + ";");
      pending.push_back(next);
      continue;
    }
    switch (instruction_id) {
      case X86_INS_RET:
        code = (instrument_flags ? std::string("fuzz_flags = (uint64_t)cf | ((uint64_t)pf << 2) | ((uint64_t)zf << 6) | ((uint64_t)sf << 7) | ((uint64_t)of << 11); ") : std::string())
             + "c->rsp += " + std::to_string(8 + (x86.op_count ? x86.operands[0].imm : 0))
             + "; return;";
        operations.emplace(pc, code);
        continue;
      case X86_INS_CLC:
        code = "cf = 0; ";
        break;
      case X86_INS_LAHF:
        code = "c->rax = (c->rax & ~UINT64_C(0xff00)) | ((uint64_t)(2 | cf | (pf << 2) | (zf << 6) | (sf << 7)) << 8); ";
        break;
      case X86_INS_SAHF:
        code = "cf = (c->rax >> 8) & 1; pf = (c->rax >> 10) & 1; zf = (c->rax >> 14) & 1; sf = (c->rax >> 15) & 1; ";
        break;
      case X86_INS_WAIT:
      case X86_INS_NOP:
      case X86_INS_ENDBR64:
        break;
      case X86_INS_MOV:
      case X86_INS_MOVABS:
      case X86_INS_MOVZX:
        code = write(x86.operands[0], read(x86.operands[1]));
        break;
      case X86_INS_MOVSX:
      case X86_INS_MOVSXD:
        code = write(x86.operands[0], "(int64_t)(" + type(x86.operands[1].size)
                                       + ")(" + read(x86.operands[1]) + ")");
        break;
      case X86_INS_LEA:
        code = write(x86.operands[0], effective_address(x86.operands[1]));
        break;
      case X86_INS_PUSH:
        if (x86.operands[0].size != 8) throw std::runtime_error("Non-64-bit push");
        code = "{ uint64_t value = " + read(x86.operands[0])
               + "; c->rsp -= 8; wrs64(c->rsp, value); } ";
        break;
      case X86_INS_POP:
        if (x86.operands[0].size != 8) throw std::runtime_error("Non-64-bit pop");
        code = "{ uint64_t value = rds64(c->rsp); c->rsp += 8; "
             + write(x86.operands[0], "value") + "} ";
        break;
      case X86_INS_ADC:
      case X86_INS_SBB: {
        const auto& dest = x86.operands[0];
        const auto kind = type(dest.size);
        const auto width = "u" + kind;
        const auto sign = literal(uint64_t{1} << (dest.size*8-1));
        const bool add = ins.id == X86_INS_ADC;
        const auto op = add ? "+" : "-";
        code = "{ uint64_t a = (" + width + ")(" + read(dest) + "), b = (" + width
             + ")(" + read(x86.operands[1]) + "); unsigned carry = cf; "
             + "unsigned __int128 u = (unsigned __int128)a " + op + " b " + op
             + " carry; __int128 p = (__int128)(" + kind + ")a " + op + " (" + kind + ")b "
             + op + " carry; uint64_t r = (" + width + ")u; "
             + "cf = u != r; of = p != (" + kind + ")r; "
             + "zf = r == 0; sf = !!(r & " + sign + "); pf = parity8((uint8_t)r); "
             + write(dest, "r") + "} ";
        break;
      }
      case X86_INS_ADD:
      case X86_INS_SUB:
      case X86_INS_CMP:
      case X86_INS_AND:
      case X86_INS_TEST:
      case X86_INS_OR:
      case X86_INS_XOR: {
        const auto& dest = x86.operands[0];
        const auto bits = dest.size * 8;
        const auto width = "u" + type(dest.size);
        const auto sign = literal(uint64_t{1} << (bits - 1));
        const auto opcode = ins.id;
        const bool subtract = opcode == X86_INS_SUB || opcode == X86_INS_CMP;
        const bool add = opcode == X86_INS_ADD;
        const auto operation = add ? "+" : subtract ? "-" : opcode == X86_INS_OR ? "|"
                             : opcode == X86_INS_XOR ? "^" : "&";
        code = "{ uint64_t a = (" + width + ")(" + read(dest) + "), b = (" + width + ")("
             + read(x86.operands[1]) + "); uint64_t r = (" + width + ")(a " + operation + " b); "
             + "zf = r == 0; sf = !!(r & " + sign + "); pf = parity8((uint8_t)r); ";
        if (add)
          code += "cf = r < a; of = !!((~(a ^ b) & (a ^ r)) & " + sign + "); ";
        else if (subtract)
          code += "cf = a < b; of = !!(((a ^ b) & (a ^ r)) & " + sign + "); ";
        else
          code += "cf = 0; of = 0; ";
        if (opcode != X86_INS_TEST && opcode != X86_INS_CMP) code += write(dest, "r");
        code += "} ";
        break;
      }
      case X86_INS_MOVNTPS:
      case X86_INS_MOVAPS:
      case X86_INS_MOVUPS:
      case X86_INS_MOVAPD:
      case X86_INS_MOVUPD:
      case X86_INS_MOVDQA:
      case X86_INS_MOVDQU:
        if (is_xmm(x86.operands[0]))
          code = xmm(x86.operands[0]) + " = " + read_xmm(x86.operands[1]) + "; ";
        else
          code = "wrx(" + effective_address(x86.operands[0]) + ", " + xmm(x86.operands[1]) + "); ";
        break;
      case X86_INS_MOVSS:
      case X86_INS_MOVSD: {
        if (x86.op_count != 2) throw std::runtime_error("String move");
        const auto& dest = x86.operands[0];
        const auto& source = x86.operands[1];
        const std::string lane = ins.id == X86_INS_MOVSS ? ".u[0]" : ".q[0]";
        if (is_xmm(dest) && is_xmm(source))
          code = xmm(dest) + lane + " = " + xmm(source) + lane + "; ";
        else if (is_xmm(dest))
          code = "{ XMM x = {0}; x" + lane + " = " + read(source) + "; " + xmm(dest) + " = x; } ";
        else
          code = write(dest, xmm(source) + lane);
        break;
      }
      case X86_INS_ANDNPS:
      case X86_INS_ANDNPD:
      case X86_INS_PANDN:
        code = xmm(x86.operands[0]) + ".vq = ~" + xmm(x86.operands[0]) + ".vq & ("
             + read_xmm(x86.operands[1]) + ").vq; ";
        break;
      case X86_INS_XORPS:
      case X86_INS_XORPD:
      case X86_INS_PXOR:
      case X86_INS_PAND:
      case X86_INS_POR:
      case X86_INS_ANDPS:
      case X86_INS_ANDPD:
      case X86_INS_ORPS:
      case X86_INS_ORPD: {
        const auto dest = xmm(x86.operands[0]);
        const auto op = ins.id == X86_INS_ANDPS || ins.id == X86_INS_ANDPD || ins.id == X86_INS_PAND ? "&"
                      : ins.id == X86_INS_ORPS || ins.id == X86_INS_ORPD || ins.id == X86_INS_POR ? "|" : "^";
        code = dest + ".vq " + op + "= (" + read_xmm(x86.operands[1]) + ").vq; ";
        break;
      }
      case X86_INS_SHL:
      case X86_INS_SAL:
      case X86_INS_SHR:
      case X86_INS_SAR: {
        const auto& dest = x86.operands[0];
        const auto bits = dest.size * 8;
        const auto width = "u" + type(dest.size);
        const bool left = ins.id == X86_INS_SHL || ins.id == X86_INS_SAL;
        const bool arithmetic = ins.id == X86_INS_SAR;
        const auto sign = literal(uint64_t{1} << (bits - 1));
        code = "{ unsigned count = (unsigned)(" + read(x86.operands[1]) + ") & "
             + (bits == 64 ? "63" : "31") + "; if (count) { uint64_t a = (" + width + ")("
             + read(dest) + "); uint64_t r = (" + width + ")("
             + (arithmetic ? "(int64_t)(" + type(dest.size) + ")a" : "a")
             + (left ? " << count" : " >> count") + "); "
             + "cf = count <= " + std::to_string(bits) + " ? ((a >> ("
             + (left ? std::to_string(bits) + " - count" : "count - 1") + ")) & 1) : "
             + (arithmetic ? "!!(a & " + sign + "); " : "0; ")
             + "zf = r == 0; sf = !!(r & " + sign + "); pf = parity8((uint8_t)r); "
             + (left ? "if (count == 1) of = sf != cf; "
                     : arithmetic ? "if (count == 1) of = 0; "
                                  : "if (count == 1) of = !!(a & " + sign + "); ")
             + write(dest, "r") + "} ";
        if (dest.size == 4 && dest.type == X86_OP_REG) code += "else { " + write(dest, read(dest)) + "} ";
        code += "} ";
        break;
      }
      case X86_INS_MOVD:
      case X86_INS_MOVQ: {
        const auto& dest = x86.operands[0];
        const auto& source = x86.operands[1];
        const std::string lane = ins.id == X86_INS_MOVD ? ".u[0]" : ".q[0]";
        if (is_xmm(dest)) {
          const auto value = is_xmm(source) ? xmm(source) + lane : read(source);
          code = "{ XMM x = {0}; x" + lane + " = " + value + "; " + xmm(dest) + " = x; } ";
        } else {
          code = write(dest, xmm(source) + lane);
        }
        break;
      }
      case X86_INS_CVTTSS2SI:
      case X86_INS_CVTTSD2SI:
      case X86_INS_CVTSS2SI:
      case X86_INS_CVTSD2SI: {
        const bool single = ins.id == X86_INS_CVTTSS2SI || ins.id == X86_INS_CVTSS2SI;
        const bool truncating = ins.id == X86_INS_CVTTSS2SI || ins.id == X86_INS_CVTTSD2SI;
        auto value = scalar(x86.operands[1], single);
        if (!truncating) value = "sse_round(c, " + value + ")";
        code = write(x86.operands[0], std::string(x86.operands[0].size == 8 ? "cvt_i64(" : "cvt_i32(")
                                    + value + ")");
        break;
      }
      case X86_INS_COMISS:
      case X86_INS_UCOMISS:
      case X86_INS_COMISD:
      case X86_INS_UCOMISD: {
        const bool single = ins.id == X86_INS_COMISS || ins.id == X86_INS_UCOMISS;
        code = "{ double a = " + scalar(x86.operands[0], single) + ", b = "
             + scalar(x86.operands[1], single)
             + "; pf = a != a || b != b; zf = pf || a == b; cf = pf || a < b; of = sf = 0; } ";
        break;
      }
      case X86_INS_MINSS:
      case X86_INS_MAXSS:
      case X86_INS_MINSD:
      case X86_INS_MAXSD: {
        const bool single = ins.id == X86_INS_MINSS || ins.id == X86_INS_MAXSS;
        const bool minimum = ins.id == X86_INS_MINSS || ins.id == X86_INS_MINSD;
        const auto dest = xmm(x86.operands[0]) + (single ? ".f[0]" : ".d[0]");
        code = "{ __typeof__(" + dest + ") b = " + scalar(x86.operands[1], single)
             + "; " + dest + " = " + dest + (minimum ? " <" : " >") + " b ? " + dest + " : b; } ";
        break;
      }
      case X86_INS_CVTSS2SD:
      case X86_INS_CVTSD2SS: {
        const bool single = ins.id == X86_INS_CVTSS2SD;
        code = xmm(x86.operands[0]) + (single ? ".d[0]" : ".f[0]") + " = ("
             + (single ? "double" : "float") + ")(" + scalar(x86.operands[1], single) + "); ";
        break;
      }
      case X86_INS_RSQRTSS:
      case X86_INS_RCPSS:
      case X86_INS_SQRTSS: {
        auto value = scalar(x86.operands[1], true);
        value = std::string(ins.id == X86_INS_RSQRTSS ? "aw_reference_rsqrt("
                          : ins.id == X86_INS_RCPSS ? "aw_reference_rcp(" : "aw_x86_sqrtf(") + value + ")";
        code = xmm(x86.operands[0]) + ".f[0] = " + value + "; ";
        break;
      }
      case X86_INS_SQRTSD:
        code = xmm(x86.operands[0]) + ".d[0] = aw_x86_sqrt(" + scalar(x86.operands[1], false) + "); ";
        break;
      case X86_INS_MOVDDUP: {
        const auto& source = x86.operands[1];
        const auto lo = is_xmm(source) ? xmm(source) + ".q[0]" : read(source);
        code = "{ uint64_t lo = " + lo + "; " + xmm(x86.operands[0]) + " = (XMM){.q={lo, lo}}; } ";
        break;
      }
      case X86_INS_MOVLHPS:
        code = xmm(x86.operands[0]) + ".q[1] = " + xmm(x86.operands[1]) + ".q[0]; ";
        break;
      case X86_INS_MOVHLPS:
        code = xmm(x86.operands[0]) + ".q[0] = " + xmm(x86.operands[1]) + ".q[1]; ";
        break;
      case X86_INS_CVTDQ2PD: {
        const auto& source = x86.operands[1];
        code = "{ XMM a = {0}; ";
        code += is_xmm(source) ? "a = " + xmm(source) + "; " : "a.q[0] = rd64(" + effective_address(source) + "); ";
        code += xmm(x86.operands[0]) + " = (XMM){.d={(double)a.i[0], (double)a.i[1]}}; } ";
        break;
      }
      case X86_INS_CVTPD2DQ:
      case X86_INS_CVTTPD2DQ:
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + ", r = {0}; "
             + "for (unsigned i=0; i<2; ++i) r.i[i] = "
             + (ins.id == X86_INS_CVTPD2DQ ? "cvt_i32(sse_round(c, a.d[i])); " : "cvt_i32(a.d[i]); ")
             + xmm(x86.operands[0]) + " = r; } ";
        break;
      case X86_INS_PEXTRW:
        code = write(x86.operands[0], xmm(x86.operands[1]) + ".w[" + std::to_string(x86.operands[2].imm & 7) + "]");
        break;
      case X86_INS_CVTPS2DQ:
      case X86_INS_CVTTPS2DQ:
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + ", r; "
             + std::string("for (unsigned i = 0; i < 4; ++i) r.i[i] = ")
             + (ins.id == X86_INS_CVTPS2DQ ? "cvt_i32(sse_round(c, a.f[i])); " : "cvt_i32(a.f[i]); ")
             + xmm(x86.operands[0]) + " = r; } ";
        break;
      case X86_INS_CMPSS: {
        const auto dest = xmm(x86.operands[0]);
        const std::string_view mnemonic(ins.mnemonic);
        static const std::map<std::string_view, std::string_view> predicates{
          {"cmpeqss","a == b"},{"cmpltss","a < b"},{"cmpless","a <= b"},
          {"cmpunordss","a != a || b != b"},{"cmpneqss","!(a == b)"},
          {"cmpnltss","!(a < b)"},{"cmpnless","!(a <= b)"},{"cmpordss","a == a && b == b"}};
        const auto predicate = predicates.find(mnemonic);
        if (predicate == predicates.end()) throw std::runtime_error("Unsupported scalar comparison");
        code = "{ float a = " + dest + ".f[0], b = " + scalar(x86.operands[1], true)
             + "; " + dest + ".u[0] = (" + std::string(predicate->second)
             + ") ? UINT32_MAX : 0; } ";
        break;
      }
      case X86_INS_CVTDQ2PS:
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + ", r; "
             + "for (unsigned i = 0; i < 4; ++i) r.f[i] = (float)a.i[i]; "
             + xmm(x86.operands[0]) + " = r; } ";
        break;
      case X86_INS_MOVSHDUP:
      case X86_INS_MOVSLDUP: {
        const unsigned k = ins.id == X86_INS_MOVSHDUP ? 1 : 0;
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + "; "
             + xmm(x86.operands[0]) + " = (XMM){.u={a.u[" + std::to_string(k)
             + "],a.u[" + std::to_string(k) + "],a.u[" + std::to_string(k+2)
             + "],a.u[" + std::to_string(k+2) + "]}}; } ";
        break;
      }
      case X86_INS_UNPCKLPS:
      case X86_INS_UNPCKHPS:
      case X86_INS_UNPCKLPD:
      case X86_INS_UNPCKHPD:
      case X86_INS_PUNPCKLBW:
      case X86_INS_PUNPCKHBW:
      case X86_INS_PUNPCKLWD:
      case X86_INS_PUNPCKHWD:
      case X86_INS_PUNPCKLDQ:
      case X86_INS_PUNPCKHDQ:
      case X86_INS_PUNPCKLQDQ:
      case X86_INS_PUNPCKHQDQ: {
        const std::string_view mnemonic(ins.mnemonic);
        const bool high = mnemonic.find("ckh") != mnemonic.npos;
        const bool quad = mnemonic.ends_with("qdq") || mnemonic.ends_with("pd");
        const unsigned lanes = quad ? 2 : mnemonic.ends_with("bw") ? 16 : mnemonic.ends_with("wd") ? 8 : 4;
        const std::string lane = quad ? ".q" : lanes == 16 ? ".b" : lanes == 8 ? ".w" : ".u";
        const auto dest = xmm(x86.operands[0]);
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + ", r; "
             + "for (unsigned i=0; i<" + std::to_string(lanes/2) + "; ++i) { "
             + "unsigned j = i + " + std::to_string(high ? lanes/2 : 0) + "; r" + lane
             + "[2*i] = a" + lane + "[j]; r" + lane + "[2*i+1] = b" + lane + "[j]; } "
             + dest + " = r; } ";
        break;
      }
      case X86_INS_PSHUFD:
      case X86_INS_SHUFPS: {
        const auto dest = xmm(x86.operands[0]);
        const unsigned mask = x86.operands[2].imm;
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + ", r; ";
        for (unsigned i=0; i<4; ++i)
          code += "r.u[" + std::to_string(i) + "] = "
                + (ins.id == X86_INS_SHUFPS && i < 2 ? "a" : "b") + ".u["
                + std::to_string((mask >> (2*i)) & 3) + "]; ";
        code += dest + " = r; } ";
        break;
      }
      case X86_INS_PSHUFLW:
      case X86_INS_PSHUFHW: {
        const unsigned first = ins.id == X86_INS_PSHUFHW ? 4 : 0;
        const unsigned mask = x86.operands[2].imm;
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + ", r = a; ";
        for (unsigned i = 0; i < 4; ++i)
          code += "r.w[" + std::to_string(first + i) + "] = a.w["
                + std::to_string(first + ((mask >> (2*i)) & 3)) + "]; ";
        code += xmm(x86.operands[0]) + " = r; } ";
        break;
      }
      case X86_INS_PADDB:
      case X86_INS_PADDW:
      case X86_INS_PADDD:
      case X86_INS_PADDQ:
      case X86_INS_PSUBB:
      case X86_INS_PSUBW:
      case X86_INS_PSUBD:
      case X86_INS_PSUBQ:
      case X86_INS_PMULLW:
      case X86_INS_PCMPEQB:
      case X86_INS_PCMPEQW:
      case X86_INS_PCMPEQD:
      case X86_INS_PMAXUB:
      case X86_INS_PMINUB: {
        const auto dest = xmm(x86.operands[0]);
        const std::string lane = name.ends_with("b") ? ".vb" : name.ends_with("w") ? ".vw"
                               : name.ends_with("q") ? ".vq" : ".vu";
        const std::string a = "a" + lane, b = "b" + lane;
        const std::string value = name.starts_with("pcmpeq") ? "(__typeof__(" + a + "))(" + a + " == " + b + ")"
                                : (name.starts_with("pmin") || name.starts_with("pmax"))
                                  ? "VSEL(" + a + (name.starts_with("pmin") ? " < " : " > ") + b + ", " + a + ", " + b + ")"
                                : a + (name.starts_with("padd") ? " + " : name.starts_with("psub") ? " - " : " * ") + b;
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + "; "
             + dest + lane + " = " + value + "; } ";
        break;
      }
      case X86_INS_PSLLW:
      case X86_INS_PSLLD:
      case X86_INS_PSLLQ:
      case X86_INS_PSRLW:
      case X86_INS_PSRLD:
      case X86_INS_PSRLQ:
      case X86_INS_PSRAW:
      case X86_INS_PSRAD: {
        const auto& source = x86.operands[1];
        const bool arithmetic = name.starts_with("psra");
        const std::string width = name.ends_with("w") ? "16" : name.ends_with("d") ? "32" : "64";
        const std::string lane = width == "16" ? (arithmetic ? ".vh" : ".vw")
                               : width == "32" ? (arithmetic ? ".vi" : ".vu") : ".vq";
        const auto dest = xmm(x86.operands[0]);
        const std::string count = source.type == X86_OP_IMM ? read(source)
                                : is_xmm(source) ? xmm(source) + ".q[0]"
                                : "rd64(" + effective_address(source) + ")";
        code = "{ uint64_t n = " + count + "; ";
        if (arithmetic) code += "if (n >= " + width + ") n = " + width + " - 1; ";
        else code += "if (n >= " + width + ") " + dest + " = (XMM){0}; else ";
        code += dest + lane + (name.starts_with("psll") ? " <<= n; } " : " >>= n; } ");
        break;
      }
      case X86_INS_PCMPISTRI:
        if (x86.operands[2].imm != 0x0d) throw std::runtime_error("Unsupported PCMPISTRI mode");
        code = "{ AWStringResult r = aw_x86_pcmpistri_words(" + xmm(x86.operands[0]) + ", "
             + read_xmm(x86.operands[1]) + "); c->rcx = r.index; cf = r.flags & 1; pf = 0; "
             + "zf = (r.flags >> 6) & 1; sf = (r.flags >> 7) & 1; of = (r.flags >> 11) & 1; } ";
        break;
      case X86_INS_CPUID:
        code = "cpu_cpuid(c); ";
        break;
      case X86_INS_BSWAP: {
        const auto& dest = x86.operands[0];
        code = write(dest, "__builtin_bswap" + std::to_string(dest.size * 8) + "(" + read(dest) + ")");
        break;
      }
      case X86_INS_CWD:
        code = "c->rdx = (c->rdx & ~UINT64_C(65535)) | (uint16_t)((int16_t)c->rax >> 15); ";
        break;
      case X86_INS_HSUBPS:
      case X86_INS_HADDPS: {
        const auto dest = xmm(x86.operands[0]);
        const std::string op = ins.id == X86_INS_HSUBPS ? " - " : " + ";
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + "; "
             + dest + " = (XMM){.f={a.f[0]" + op + "a.f[1], a.f[2]" + op
             + "a.f[3], b.f[0]" + op + "b.f[1], b.f[2]" + op + "b.f[3]}}; } ";
        break;
      }
      case X86_INS_AESIMC:
        code = xmm(x86.operands[0]) + " = aw_x86_aesimc(" + read_xmm(x86.operands[1]) + "); ";
        break;
      case X86_INS_AESDEC:
      case X86_INS_AESDECLAST:
        code = xmm(x86.operands[0]) + " = aw_x86_aesdec(" + xmm(x86.operands[0]) + ", "
             + read_xmm(x86.operands[1]) + ", " + (ins.id == X86_INS_AESDECLAST ? "1" : "0") + "); ";
        break;
      case X86_INS_AESENC:
      case X86_INS_AESENCLAST:
      case X86_INS_AESKEYGENASSIST:
        operations.emplace(pc, "bad_insn(c, " + literal(pc) + ", \"" + ins.mnemonic
                               + " " + ins.op_str + "\"); return;");
        continue;
      case X86_INS_ADDPD:
      case X86_INS_SUBPD:
      case X86_INS_MULPD:
        code = "{ XMM a = " + xmm(x86.operands[0]) + ", b = " + read_xmm(x86.operands[1]) + "; "
             + "for (unsigned i=0; i<2; ++i) a.d[i] = aw_x86_binary(a.d[i], b.d[i], '"
             + (ins.id == X86_INS_ADDPD ? "+" : ins.id == X86_INS_SUBPD ? "-" : "*")
             + "'); " + xmm(x86.operands[0]) + " = a; } ";
        break;
      case X86_INS_CVTPD2PS:
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + "; "
             + xmm(x86.operands[0]) + " = (XMM){.f={(float)a.d[0], (float)a.d[1], 0, 0}}; } ";
        break;
      case X86_INS_PINSRW:
        code = xmm(x86.operands[0]) + ".w[" + std::to_string(x86.operands[2].imm & 7)
             + "] = (uint16_t)(" + read(x86.operands[1]) + "); ";
        break;
      case X86_INS_PMULUDQ: {
        const auto dest = xmm(x86.operands[0]);
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + "; "
             + dest + " = (XMM){.q={(uint64_t)a.u[0] * b.u[0], (uint64_t)a.u[2] * b.u[2]}}; } ";
        break;
      }
      case X86_INS_MOVMSKPD:
      case X86_INS_MOVMSKPS: {
        const bool doubles = ins.id == X86_INS_MOVMSKPD;
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + "; uint32_t mask = 0; "
             + (doubles ? "for (unsigned i=0; i<2; ++i) mask |= (uint32_t)(a.q[i] >> 63) << i; "
                        : "for (unsigned i=0; i<4; ++i) mask |= (a.u[i] >> 31) << i; ")
             + write(x86.operands[0], "mask") + "} ";
        break;
      }
      case X86_INS_CVTPS2PD: {
        const auto& src = x86.operands[1];
        const auto lo = is_xmm(src) ? xmm(src) + ".q[0]" : read(src);
        code = "{ XMM a = {.q={" + lo + ", 0}}; "
             + xmm(x86.operands[0]) + " = (XMM){.d={a.f[0], a.f[1]}}; } ";
        break;
      }
      case X86_INS_SQRTPS:
      case X86_INS_RCPPS:
      case X86_INS_MAXPS:
      case X86_INS_MINPS:
      case X86_INS_CMPPS: {
        const auto dest = xmm(x86.operands[0]);
        std::string expression;
        if (name == "sqrtps") expression = "r.f[i] = aw_x86_sqrtf(b.f[i])";
        else if (name == "rcpps") expression = "r.f[i] = aw_reference_rcp(b.f[i])";
        else if (name == "minps") expression = "r.f[i] = a.f[i] < b.f[i] ? a.f[i] : b.f[i]";
        else if (name == "maxps") expression = "r.f[i] = a.f[i] > b.f[i] ? a.f[i] : b.f[i]";
        else if (name == "cmpltps") expression = "r.u[i] = a.f[i] < b.f[i] ? UINT32_MAX : 0";
        else throw std::runtime_error("Unsupported packed float comparison");
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + ", r; "
             + "for (unsigned i = 0; i < 4; ++i) " + expression + "; " + dest + " = r; } ";
        break;
      }
      case X86_INS_PCMPGTB:
      case X86_INS_PCMPGTW:
      case X86_INS_PCMPGTD: {
        const auto dest = xmm(x86.operands[0]);
        const std::string lane = name.ends_with("b") ? ".vc" : name.ends_with("w") ? ".vh" : ".vi";
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + "; "
             + dest + lane + " = (a" + lane + " > b" + lane + "); } ";
        break;
      }
      case X86_INS_PACKSSDW:
      case X86_INS_PACKSSWB:
      case X86_INS_PACKUSWB: {
        const bool words = ins.id == X86_INS_PACKSSDW;
        const auto dest = xmm(x86.operands[0]);
        const std::string half = words ? "4" : "8";
        const std::string from = words ? ".i" : ".h";
        const bool signed_bytes = ins.id == X86_INS_PACKSSWB;
        const std::string to = words ? ".h" : signed_bytes ? ".c" : ".b";
        const std::string low = words ? "-32768" : signed_bytes ? "-128" : "0";
        const std::string high = words ? "32767" : signed_bytes ? "127" : "255";
        code = "{ XMM a[2] = {" + dest + ", " + read_xmm(x86.operands[1]) + "}, r; "
             + "for (unsigned i = 0; i < 2 * " + half + "; ++i) { "
             + "int32_t v = a[i / " + half + "]" + from + "[i % " + half + "]; "
             + "r" + to + "[i] = v < " + low + " ? " + low + " : v > " + high + " ? " + high
             + " : v; } " + dest + " = r; } ";
        break;
      }
      case X86_INS_PMADDWD:
      case X86_INS_PMULHW: {
        const auto dest = xmm(x86.operands[0]);
        code = "{ XMM a = " + dest + ", b = " + read_xmm(x86.operands[1]) + ", r; ";
        if (ins.id == X86_INS_PMADDWD)
          code += "for (unsigned i=0; i<4; ++i) r.u[i] = (uint32_t)(a.h[2*i] * b.h[2*i]) "
                  "+ (uint32_t)(a.h[2*i+1] * b.h[2*i+1]); ";
        else code += "for (unsigned i=0; i<8; ++i) r.h[i] = (a.h[i] * b.h[i]) >> 16; ";
        code += dest + " = r; } ";
        break;
      }
      case X86_INS_PMOVMSKB:
        code = "{ XMM a = " + read_xmm(x86.operands[1]) + "; uint32_t mask = 0; "
             + "for (unsigned i = 0; i < 16; ++i) mask |= (uint32_t)(a.b[i] >> 7) << i; "
             + write(x86.operands[0], "mask") + "} ";
        break;
      case X86_INS_PSLLDQ:
      case X86_INS_PSRLDQ: {
        const auto dest = xmm(x86.operands[0]);
        const unsigned bytes = x86.operands[1].imm;
        code = "{ XMM a = " + dest + ", r = {0}; ";
        if (bytes < 16) {
          const auto count = std::to_string(16 - bytes);
          const auto index = "i + " + std::to_string(bytes);
          code += "for (unsigned i = 0; i < " + count + "; ++i) ";
          code += ins.id == X86_INS_PSLLDQ ? "r.b[" + index + "] = a.b[i]; "
                                          : "r.b[i] = a.b[" + index + "]; ";
        }
        code += dest + " = r; } ";
        break;
      }
      case X86_INS_ADDPS:
      case X86_INS_SUBPS:
      case X86_INS_MULPS:
      case X86_INS_DIVPS: {
        const auto opcode = ins.id;
        const auto op = opcode == X86_INS_ADDPS ? "+" : opcode == X86_INS_SUBPS ? "-"
                      : opcode == X86_INS_MULPS ? "*" : "/";
        code = "{ XMM a = " + xmm(x86.operands[0]) + ", b = " + read_xmm(x86.operands[1]) + "; "
             + "for (unsigned i=0; i<4; ++i) a.f[i] = aw_x86_binaryf(a.f[i], b.f[i], '" + op
             + "'); " + xmm(x86.operands[0]) + " = a; } ";
        break;
      }
      case X86_INS_CVTSI2SS:
      case X86_INS_CVTSI2SD: {
        const auto& source = x86.operands[1];
        const auto lane = ins.id == X86_INS_CVTSI2SS ? ".f[0]" : ".d[0]";
        code = xmm(x86.operands[0]) + lane + " = (" + type(source.size) + ")("
             + read(source) + "); ";
        break;
      }
      case X86_INS_ADDSS:
      case X86_INS_MULSS:
      case X86_INS_SUBSS:
      case X86_INS_DIVSS:
      case X86_INS_ADDSD:
      case X86_INS_MULSD:
      case X86_INS_SUBSD:
      case X86_INS_DIVSD: {
        const std::string_view mnemonic(ins.mnemonic);
        const bool single = mnemonic.ends_with("ss");
        const std::string lane = single ? ".f[0]" : ".d[0]";
        const std::string getter = single ? "rdf" : "rdd";
        const auto& source = x86.operands[1];
        const auto value = is_xmm(source) ? xmm(source) + lane
                         : getter + "(" + effective_address(source) + ")";
        const auto op = mnemonic.starts_with("add") ? "+" : mnemonic.starts_with("sub") ? "-"
                      : mnemonic.starts_with("mul") ? "*" : "/";
        const auto dest = xmm(x86.operands[0]) + lane;
        code = dest + " = " + (single ? "aw_x86_binaryf(" : "aw_x86_binary(")
             + dest + ", " + value + ", '" + op + "'); ";
        break;
      }
      case X86_INS_IDIV:
      case X86_INS_DIV: {
        const auto& divisor = x86.operands[0];
        const bool is_signed = ins.id == X86_INS_IDIV;
        if (divisor.size < 4) {
          const std::string kind = std::string(is_signed ? "" : "u") + type(divisor.size);
          const std::string wide_kind = std::string(is_signed ? "" : "u") + type(2 * divisor.size);
          const std::string numerator = divisor.size == 1 ? "(uint16_t)c->rax"
             : "((uint32_t)(uint16_t)c->rdx << 16) | (uint16_t)c->rax";
          code = "{ " + wide_kind + " n = (" + wide_kind + ")(" + numerator + "); "
               + kind + " d = (" + kind + ")(" + read(divisor) + "); ";
          if (divisor.size == 1) {
            code += "c->rax = (c->rax & ~UINT64_C(65535)) | (uint8_t)(n / d) "
                    "| ((uint16_t)(uint8_t)(n % d) << 8); } ";
          } else {
            code += "c->rax = (c->rax & ~UINT64_C(65535)) | (uint16_t)(n / d); "
                    "c->rdx = (c->rdx & ~UINT64_C(65535)) | (uint16_t)(n % d); } ";
          }
          break;
        }
        const bool wide = divisor.size == 8;
        const std::string kind = wide ? "__int128" : "int64_t";
        const std::string unsigned_kind = wide ? "unsigned __int128" : "uint64_t";
        const std::string mode = is_signed ? kind : unsigned_kind;
        code = "{ " + mode + " n = (" + mode + ")(((" + unsigned_kind + ")"
             + (wide ? "c->rdx << 64) | c->rax)" : "(uint32_t)c->rdx << 32) | (uint32_t)c->rax)")
             + "; " + mode + " d = (" + (is_signed ? "" : "u") + type(divisor.size) + ")("
             + read(divisor) + "); c->rax = (u" + type(divisor.size) + ")(n / d); "
             + "c->rdx = (u" + type(divisor.size) + ")(n % d); } ";
        break;
      }
      case X86_INS_MUL:
      case X86_INS_IMUL: {
        if (x86.op_count == 1) {
          const auto& source = x86.operands[0];
          const auto bits = std::to_string(source.size * 8);
          const auto signed_kind = type(source.size);
          const auto unsigned_kind = "u" + signed_kind;
          const bool signed_product = ins.id == X86_INS_IMUL;
          const auto operand_kind = signed_product ? signed_kind : unsigned_kind;
          const std::string product_kind = signed_product ? "__int128" : "unsigned __int128";
          code = "{ " + product_kind + " p = (" + product_kind + ")(" + operand_kind
               + ")c->rax * (" + operand_kind + ")(" + read(source) + "); ";
          if (source.size == 1) {
            code += "c->rax = (c->rax & ~UINT64_C(65535)) | (uint16_t)p; ";
          } else {
            const std::string preserve = source.size == 2 ? "(c->rax & ~UINT64_C(65535)) | " : "";
            const std::string preserve_high = source.size == 2 ? "(c->rdx & ~UINT64_C(65535)) | " : "";
            code += "c->rax = " + preserve + "(" + unsigned_kind + ")p; c->rdx = "
                 + preserve_high + "(" + unsigned_kind + ")((unsigned __int128)p >> " + bits + "); ";
          }
          code += signed_product ? "cf = of = p != (" + signed_kind + ")p; } "
                                 : "cf = of = (p >> " + bits + ") != 0; } ";
          break;
        }
        const auto& dest = x86.operands[0];
        const auto& a = x86.op_count == 3 ? x86.operands[1] : dest;
        const auto& b = x86.operands[x86.op_count-1];
        const auto kind = type(dest.size);
        const auto sign = literal(uint64_t{1} << (dest.size * 8 - 1));
        code = "{ __int128 product = (__int128)(" + kind + ")(" + read(a) + ") * ("
             + kind + ")(" + read(b) + "); uint64_t r = (u" + kind + ")product; "
             + "cf = of = product != (__int128)(" + kind + ")r; "
             + "zf = r == 0; sf = !!(r & " + sign + "); pf = parity8((uint8_t)r); "
             + write(dest, "r") + "} ";
        break;
      }
      case X86_INS_CALL: {
        const auto& target = x86.operands[0];
        if (target.type != X86_OP_IMM) {
          const auto imported = target.type == X86_OP_MEM && target.mem.base == X86_REG_RIP
                              ? imports.find(next + target.mem.disp) : imports.end();
          if (imported != imports.end()) {
            const auto& name = imported->second;
            if (name.ends_with("setjmp") || name.ends_with("_setjmp"))
              throw std::runtime_error("Imported setjmp");
            code = "{ extern void I_" + name + "(CPU *); c->rsp -= 8; "
                 + "wrs64(c->rsp, " + literal(next) + "); I_" + name + "(c); c->rsp += 8; } ";
            if (name.ends_with("_ExitProcess") || name.ends_with("_TerminateProcess")
                || name.ends_with("_FatalExit")) {
              operations.emplace(pc, code + "return;");
              continue;
            }
          } else {
            code = "{ uint64_t target = " + read(target) + "; c->rsp -= 8; "
                 + "wrs64(c->rsp, " + literal(next) + "); call_ind(c, target); } ";
          }
          break;
        }
        const auto dest = static_cast<uint64_t>(target.imm);
        if (special_calls.contains(dest) || !functions.contains(dest))
          throw std::runtime_error("Unresolved or special direct call");
        code = "{ extern void F_" + hex(dest) + "(CPU *); c->rsp -= 8; "
             + "wrs64(c->rsp, " + literal(next) + "); F_" + hex(dest) + "(c); } ";
        break;
      }
      case X86_INS_BSF:
      case X86_INS_BSR: {
        const auto value = read(x86.operands[1]);
        const std::string scan = ins.id == X86_INS_BSF ? "__builtin_ctzll(a)" : "63 - __builtin_clzll(a)";
        code = "{ uint64_t a = " + value + "; zf = a == 0; if (a) { " + write(x86.operands[0], scan) + "} } ";
        break;
      }
      case X86_INS_RCR: {
        const auto& dest = x86.operands[0];
        const auto bits = dest.size * 8;
        code = "{ unsigned count = (" + read(x86.operands[1]) + ") & " + (bits == 64 ? "63" : "31")
             + "; uint64_t r = " + read(dest) + "; if (count == 1) of = ((r >> " + std::to_string(bits-1)
             + ") & 1) ^ cf; ";
        if (bits < 32) code += "count %= " + std::to_string(bits+1) + "; ";
        code += "while (count--) { unsigned carry = r & 1; r = (r >> 1) | ((uint64_t)cf << "
              + std::to_string(bits-1) + "); cf = carry; } " + write(dest, "r") + "} ";
        break;
      }
      case X86_INS_XADD: {
        const auto& dest = x86.operands[0];
        const auto& source = x86.operands[1];
        const auto kind = "u" + type(dest.size);
        const auto sign = literal(uint64_t{1} << (dest.size*8-1));
        code = "{ " + kind + " b = " + read(source) + ", a = ";
        if (x86.prefix[0] == X86_PREFIX_LOCK) {
          if (dest.type != X86_OP_MEM) throw std::runtime_error("Locked XADD requires memory");
          code += "__atomic_fetch_add((" + kind + "*)(uintptr_t)" + effective_address(dest) + ", b, __ATOMIC_SEQ_CST); ";
        } else code += read(dest) + "; ";
        code += kind + " r = a + b; cf = r < a; of = !!((~(a ^ b) & (a ^ r)) & " + sign
              + "); zf = r == 0; sf = !!(r & " + sign + "); pf = parity8((uint8_t)r); ";
        if (x86.prefix[0] != X86_PREFIX_LOCK && dest.type == X86_OP_MEM) code += write(dest, "r");
        code += write(source, "a");
        if (x86.prefix[0] != X86_PREFIX_LOCK && dest.type == X86_OP_REG) code += write(dest, "r");
        code += "} ";
        break;
      }
      case X86_INS_NOT:
        code = write(x86.operands[0], "~(" + read(x86.operands[0]) + ")");
        break;
      case X86_INS_XCHG: {
        const auto& a = x86.operands[0];
        const auto& b = x86.operands[1];
        if (a.type != X86_OP_REG || b.type != X86_OP_REG)
          throw std::runtime_error("Atomic exchange");
        code = "{ uint64_t a = " + read(a) + ", b = " + read(b) + "; "
             + write(a, "b") + write(b, "a") + "} ";
        break;
      }
      case X86_INS_BT:
      case X86_INS_BTS:
      case X86_INS_BTR:
      case X86_INS_BTC: {
        const auto& dest = x86.operands[0];
        const auto& offset = x86.operands[1];
        const std::string edit = ins.id == X86_INS_BTS ? "v | mask" : ins.id == X86_INS_BTR ? "v & ~mask" : "v ^ mask";
        if (dest.type == X86_OP_MEM && offset.type == X86_OP_REG) {
          code = "{ int64_t index = (" + type(offset.size) + ")(" + read(offset)
               + "); uint64_t addr = " + effective_address(dest)
               + " + (index >> 3); uint8_t v = rd8(addr), mask = 1U << (index & 7); cf = !!(v & mask); ";
          if (ins.id != X86_INS_BT) code += "wr8(addr, " + edit + "); ";
        } else {
          code = "{ uint64_t v = " + read(dest) + ", mask = UINT64_C(1) << (("
               + read(offset) + ") & " + std::to_string(dest.size * 8 - 1) + "); cf = !!(v & mask); ";
          if (ins.id != X86_INS_BT) code += write(dest, edit);
        }
        code += "} ";
        break;
      }
      case X86_INS_SHLD:
      case X86_INS_SHRD: {
        const auto& dest = x86.operands[0];
        const auto kind = "u" + type(dest.size);
        const auto bits = std::to_string(dest.size * 8);
        const bool left = ins.id == X86_INS_SHLD;
        code = "{ uint64_t a = " + read(dest) + ", b = " + read(x86.operands[1])
             + "; unsigned n = (" + read(x86.operands[2]) + ") & " + (dest.size == 8 ? "63" : "31")
             + "; if (n && n <= " + bits + ") { "
             + kind + " r = n == " + bits + " ? b : "
             + (left ? "(a << n) | (b >> (" + bits + " - n))" : "(a >> n) | (b << (" + bits + " - n))")
             + "; cf = " + (left ? "(a >> (" + bits + " - n))" : "(a >> (n - 1))")
             + " & 1; zf = r == 0; sf = r >> (" + bits + " - 1); pf = parity8(r); "
             + write(dest, "r") + "}";
        if (dest.size == 4 && dest.type == X86_OP_REG) code += " else { " + write(dest, "a") + "}";
        code += " } ";
        break;
      }
      case X86_INS_CWDE:
        code = "c->rax = (uint32_t)(int32_t)(int16_t)c->rax; ";
        break;
      case X86_INS_UD2:
      case X86_INS_INT3:
      case X86_INS_HLT:
        operations.emplace(pc, "bad_insn(c, " + literal(pc) + ", \"" + ins.mnemonic + "\"); return;");
        continue;
      case X86_INS_CDQE:
        code = "c->rax = (uint64_t)(int64_t)(int32_t)c->rax; ";
        break;
      case X86_INS_CDQ:
        code = "c->rdx = (uint32_t)((int32_t)c->rax >> 31); ";
        break;
      case X86_INS_CQO:
        code = "c->rdx = (uint64_t)((int64_t)c->rax >> 63); ";
        break;
      case X86_INS_INC:
      case X86_INS_DEC: {
        const auto& dest = x86.operands[0];
        const auto width = "u" + type(dest.size);
        const auto sign = literal(uint64_t{1} << (dest.size * 8 - 1));
        const bool inc = ins.id == X86_INS_INC;
        code = "{ uint64_t a = (" + width + ")(" + read(dest) + "), r = (" + width
             + ")(a " + (inc ? "+" : "-") + " 1); of = a == " + sign + (inc ? " - 1" : "")
             + "; zf = r == 0; sf = !!(r & " + sign + "); pf = parity8((uint8_t)r); "
             + write(dest, "r") + "} ";
        break;
      }
      case X86_INS_ROR:
      case X86_INS_ROL: {
        const auto& dest = x86.operands[0];
        const auto bits = dest.size * 8;
        const auto n = std::to_string(bits);
        const auto width = "u" + type(dest.size);
        const bool left = ins.id == X86_INS_ROL;
        const auto sign = literal(uint64_t{1} << (bits - 1));
        code = "{ unsigned masked = (unsigned)(" + read(x86.operands[1]) + ") & "
             + (bits == 64 ? "63" : "31") + "; unsigned count = masked % " + n
             + "; uint64_t a = " + read(dest) + ", r = a; if (masked) { "
             + "if (count) r = (" + width + ")((a " + (left ? "<<" : ">>")
             + " count) | (a " + (left ? ">>" : "<<") + " (" + n + " - count))); cf = "
             + (left ? "r & 1" : "!!(r & " + sign + ")") + "; if (masked == 1) of = "
             + (left ? "!!(r & " + sign + ") != cf"
                     : "((r >> " + std::to_string(bits-1) + ") ^ (r >> " + std::to_string(bits-2) + ")) & 1")
             + "; " + write(dest, "r") + "} ";
        if (dest.size == 4 && dest.type == X86_OP_REG) code += "else { " + write(dest, "a") + "} ";
        code += "} ";
        break;
      }
      case X86_INS_NEG: {
        const auto& dest = x86.operands[0];
        const auto width = "u" + type(dest.size);
        const auto sign = literal(uint64_t{1} << (dest.size * 8 - 1));
        code = "{ uint64_t a = (" + width + ")(" + read(dest) + "), r = (" + width
             + ")(0ull - a); cf = a != 0; of = a == " + sign
             + "; zf = r == 0; sf = !!(r & " + sign + "); pf = parity8((uint8_t)r); "
             + write(dest, "r") + "} ";
        break;
      }
      case X86_INS_JMP:
        if (x86.operands[0].type != X86_OP_IMM) {
          const auto& target = x86.operands[0];
          const auto jump = jumps.find(pc);
          if (jump == jumps.end()) throw std::runtime_error("Missing indirect jump metadata");
          const auto imported = target.type == X86_OP_MEM && target.mem.base == X86_REG_RIP
                              ? imports.find(next + target.mem.disp) : imports.end();
          if (imported != imports.end()) {
            const auto& name = imported->second;
            code = "{ extern void I_" + name + "(CPU *); I_" + name + "(c); c->rsp += 8; return; }";
          } else if (jump->second.empty()) {
            code = "{ uint64_t target = " + read(target) + "; call_ind(c, target); return; }";
          } else {
            code = "{ uint64_t target = " + read(target) + "; switch (target) { ";
            for (const auto branch : jump->second) {
              pending.push_back(branch);
              code += "case " + literal(branch) + ": goto L_" + hex(branch) + "; ";
            }
            code += "default: bad_jump(c, target, " + literal(pc) + "); return; } }";
          }
          operations.emplace(pc, code);
          continue;
        }
        next = x86.operands[0].imm;
        if ((next < address || next >= end) && functions.contains(next) &&
            !special_calls.contains(next)) {
          operations.emplace(pc, "{ extern void F_" + hex(next) + "(CPU *); F_"
                                 + hex(next) + "(c); return; }");
          continue;
        }
        break;
      default:
        if (const auto* condition = jump_condition(ins.id)) {
          if (x86.operands[0].type != X86_OP_IMM)
            throw std::runtime_error("Invalid conditional jump");
          const auto target = static_cast<uint64_t>(x86.operands[0].imm);
          code = "if (" + std::string(condition) + ") goto L_" + hex(target) + "; ";
          pending.push_back(target);
          break;
        }
        {
          const std::string_view mnemonic(ins.mnemonic);
          const bool set = mnemonic.starts_with("set");
          if (set || mnemonic.starts_with("cmov")) {
            static const std::map<std::string_view,unsigned> conditions{
              {"a",X86_INS_JA},{"ae",X86_INS_JAE},{"b",X86_INS_JB},{"be",X86_INS_JBE},
              {"e",X86_INS_JE},{"ne",X86_INS_JNE},{"g",X86_INS_JG},{"ge",X86_INS_JGE},
              {"l",X86_INS_JL},{"le",X86_INS_JLE},{"o",X86_INS_JO},{"no",X86_INS_JNO},
              {"s",X86_INS_JS},{"ns",X86_INS_JNS},{"p",X86_INS_JP},{"np",X86_INS_JNP}};
            const auto found = conditions.find(mnemonic.substr(set ? 3 : 4));
            if (found == conditions.end()) throw std::runtime_error("Unsupported condition");
            const std::string condition = jump_condition(found->second);
            const auto& dest = x86.operands[0];
            if (set) code = write(dest, "(" + condition + ") ? 1 : 0");
            else if (dest.size == 4)
              code = write(dest, "(" + condition + ") ? (" + read(x86.operands[1]) + ") : (" + read(dest) + ")");
            else code = "if (" + condition + ") { " + write(dest, read(x86.operands[1])) + "} ";
            break;
          }
        }
        throw std::runtime_error(std::string("Unsupported instruction ") + ins.mnemonic);
    }
    operations.emplace(pc, code + "goto L_" + hex(next) + ";");
    pending.push_back(next);
  }
  std::ostringstream result;
  result << "void F_" << hex(address) << "(CPU *c) {\n"
         << (instrument_flags
             ? "    int cf = fuzz_flags & 1, zf = (fuzz_flags >> 6) & 1, sf = (fuzz_flags >> 7) & 1, of = (fuzz_flags >> 11) & 1, pf = (fuzz_flags >> 2) & 1;\n"
             : "    int cf = 0, zf = 0, sf = 0, of = 0, pf = 1;\n")
         << "    c->fn = 0x" << hex(address) << "ull;\n";
  for (const auto& [pc, opcode] : operations)
    result << "L_" << hex(pc) << ":; " << opcode << '\n';
  result << "}\n";
  return result.str();
}
}

std::string aw::translate_instructions(const Bytes& bytes, uint64_t address, bool instrument_flags) {
  Decoder decoder;
  return emit(decoder, {address, bytes.size(), 0}, bytes,
              address, address + bytes.size(), {address}, {}, {}, {}, instrument_flags);
}

#ifndef AW_TRANSLATE_LIBRARY
#include "estimate_header.hpp"
int main(int argc, char** argv) try {
  if (argc != 4 && argc != 5) {
    std::cerr << "Usage: aw-translate EXE FUNCTION_RANGES FUNCTION_METADATA [OUTPUT_DIRECTORY]\n";
    return 2;
  }
  const auto bytes = aw::read_executable(argv[1]);
  const auto pe = aw::le(bytes, 0x3c, 4);
  const auto base = aw::le(bytes, pe + 48, 8);
  const auto table = pe + 24 + aw::le(bytes, pe + 20, 2);
  std::vector<Section> sections;
  for (unsigned i = 0; i < aw::le(bytes, pe + 6, 2); ++i) {
    const auto at = table + i * 40;
    const auto size = std::min(aw::le(bytes, at + 8, 4), aw::le(bytes, at + 16, 4));
    const auto offset = aw::le(bytes, at + 20, 4);
    if (offset > bytes.size() || size > bytes.size() - offset)
      throw std::runtime_error("Invalid PE section");
    if (aw::le(bytes, at + 36, 4) & 0x20000000)
      sections.push_back({base + aw::le(bytes, at + 12, 4), size, offset});
  }

  std::ifstream ranges(argv[2]);
  if (!ranges) throw std::runtime_error("Cannot open function ranges");
  std::ifstream metadata(argv[3]);
  if (!metadata) throw std::runtime_error("Cannot open function metadata");
  std::set<uint64_t> functions, special_calls;
  std::map<uint64_t, std::string> imports;
  std::map<uint64_t, std::vector<uint64_t>> jumps;
  std::string category;
  uint64_t target;
  while (metadata >> category >> std::hex >> target) {
    if (category == "function") functions.insert(target);
    else if (category == "special") special_calls.insert(target);
    else if (category == "import") {
      std::string name;
      if (!(metadata >> name)) throw std::runtime_error("Invalid import");
      imports.emplace(target, name);
    }
    else if (category == "jump") {
      std::string branches;
      if (!(metadata >> branches)) throw std::runtime_error("Invalid jump metadata");
      auto& targets = jumps[target];
      if (branches != "-") {
        std::istringstream entries(branches);
        for (std::string addr; std::getline(entries, addr, ',');)
          targets.push_back(std::stoull(addr, nullptr, 16));
      }
    }
    else throw std::runtime_error("Unknown metadata entry");
  }
  if (!metadata.eof() || functions.empty())
    throw std::runtime_error("Invalid function metadata");
  Decoder decoder;
  std::string generated = "#include \"cpu.h\"\n#include \"x86_estimates.h\"\n#include \"x86_semantics.h\"\n";
  std::size_t translated = 0, unsupported = 0;
  std::map<std::string, unsigned> blockers;
  uint64_t start, end;
  while (ranges >> std::hex >> start >> end) {
    const auto section = std::find_if(sections.begin(), sections.end(), [&](const Section& item) {
      return start >= item.address && start - item.address < item.size;
    });
    try {
      if (section == sections.end()) throw std::runtime_error("Missing code section");
      generated += emit(decoder, *section, bytes, start, end, functions, special_calls, imports, jumps);
      ++translated;
    } catch (const std::runtime_error& error) {
      std::cerr << "unsupported " << hex(start)
                                       << " (" << error.what() << ")\n";
      ++blockers[error.what()];
      ++unsupported;
    }
  }
  for (const auto& [reason, count] : blockers) std::cerr << count << " " << reason << '\n';
  std::cerr << translated << " translated, " << unsupported << " unsupported\n";
  if (!translated || unsupported || !ranges.eof()) return 1;
  if (argc == 4) {
    std::cout << generated;
  } else {
    const std::filesystem::path output(argv[4]);
    if (!std::filesystem::create_directory(output))
      throw std::runtime_error("Translation directory already exists");
    std::ofstream semantics(output / "x86_semantics.h");
    if (!(semantics << aw_semantics_source)) throw std::runtime_error("Cannot write instruction helpers");
    std::ofstream estimates(output / "x86_estimates.h");
    if (!(estimates << aw_estimates_source)) throw std::runtime_error("Cannot write estimate helpers");
    std::ofstream code(output / "code_000.c");
    if (!(code << generated)) throw std::runtime_error("Cannot write translated code");
    std::ofstream header(output / "funcs.h");
    header << "#pragma once\n";
    for (const auto guest : functions) header << "void F_" << hex(guest) << "(CPU *c);\n";
    for (const auto& [unused, name] : imports) header << "void I_" << name << "(CPU *c);\n";
    if (!header) throw std::runtime_error("Cannot write function declarations");
  }
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
#endif
