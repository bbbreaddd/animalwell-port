#include "shader_cleanup.hpp"
#include <iostream>
#include <stdexcept>

int main() {
  try {
    const std::string table =
        "vec4 x0[3];\n x0[0u].x = 1.0;\n x0[1u].x = -2.5e-1;\n"
        " x0[2u].x = 3.0;\n";
    auto folded = aw::fold_constant_tables(table + "o0.x = x0[index].x;");
    if (folded.find("const float x0[3]") == std::string::npos ||
        folded.find("1.0, -2.5e-1, 3.0") == std::string::npos ||
        folded.find("o0.x = x0[index];") == std::string::npos)
      throw std::runtime_error("Literal table was not folded");
    auto unchanged = [&](const std::string &source) {
      if (aw::fold_constant_tables(source) != source)
        throw std::runtime_error("Unsafe table rewrite: " + source);
    };
    for (const char *suffix : {
             "x0[i].x = 4.0;", "x0[i].x += 1.0;", "++x0[i].x;",
             "x0[i].x--;", "o0 = x0[i];", "o0.y = x0[i].y;",
             "(x0[i].x) = 4.0;", "++(x0[i].x);",
             "o0.xy = x0[i].xx;", "consume(x0);",
             "x0[i].x.x = 1.0;",
             "void mutate(inout float a) {} mutate(x0[i].x);",
             "void mutate(out float a) {} mutate(x0[i].x);",
             "modf(1.0, x0[i].x);"})
      unchanged(table + suffix);
    unchanged("vec4 x0[2]; x0[0].x = 1.0; o0.x = x0[i].x;");
    unchanged("vec4 x0[2]; x0[0].x = 1.0; x0[1].y = 2.0; o0.x = x0[i].x;");
    unchanged("vec4 x0[2]; x0[0].x = 1.0; x0[0].x = 2.0; o0.x = x0[i].x;");
    unchanged("vec4 x0[2]; x0[0].x = 1.0; x0[01].x = 2.0; o0.x = x0[i].x;");
    unchanged("vec4 x0[1]; x0[0].x = input_value; o0.x = x0[i].x;");
    unchanged("vec4 x0[99999999999999999999];");
    unchanged("vec4 x0[1025];");
    std::cout << "PASS: constant table folding and mutation/undefined-lane guards\n";
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
