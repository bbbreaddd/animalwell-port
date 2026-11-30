#include "shader_cleanup.hpp"
#include <regex>
#include <vector>

namespace aw {
std::string fold_constant_tables(std::string source) {
  // Calls with output parameters could mutate an otherwise read-only element.
  if (std::regex_search(source,
          std::regex(R"((?:[(,]\s*(?:inout|out)\b|\b(?:modf|frexp)\s*\())")))
    return source;
  const std::regex declaration(R"(vec4 (x[0-9]+)\[([1-9][0-9]*)\];)");
  const std::string number =
      R"([+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?)";
  size_t position = 0;
  std::smatch match;
  while (std::regex_search(source.cbegin() + position, source.cend(), match,
                           declaration)) {
    const size_t begin = position + match.position();
    const size_t end = begin + match.length();
    position = end;
    const std::string name = match[1];
    if (match[2].length() > 4)
      continue;
    const unsigned count = std::stoul(match[2]);
    if (count > 1024)
      continue;
    const std::regex store("\\s*" + name +
        "\\[([0-9]+)u?\\]\\.([xyzw]) = (" + number + ");");
    size_t cursor = end;
    std::vector<std::string> values;
    std::string component;
    while (values.size() < count &&
           std::regex_search(source.cbegin() + cursor, source.cend(), match,
                             store, std::regex_constants::match_continuous)) {
      if (match[1].length() > 4 ||
          (match[1].length() > 1 && match[1].str().front() == '0') ||
          std::stoul(match[1]) != values.size() ||
          (!component.empty() && match[2] != component))
        break;
      component = match[2];
      values.push_back(match[3]);
      cursor += match.length();
    }
    if (values.size() != count)
      continue;

    // Only literal initialization followed by reads of this one component is
    // eligible. Other lanes remain undefined in the original vec4 table.
    const std::regex reference("\\b" + name + "\\[([^\\]\\n]+)\\]\\." +
                               component + "\\b");
    const std::regex swizzle("\\b" + name + "\\[[^\\]\\n]+\\]\\." +
                             component + R"(\s*\.)");
    const std::regex write("\\b" + name + "\\[[^\\]\\n]+\\]\\." +
        component + R"(\b\s*\)*\s*(?:=(?!=)|[+*/%&|^-]=|\+\+|--))");
    std::string remainder = source.substr(0, begin) + source.substr(cursor);
    if (std::regex_search(remainder, write) ||
        std::regex_search(remainder, swizzle) ||
        std::regex_search(remainder,
                          std::regex("(?:\\+\\+|--)\\s*\\(*\\s*" + name)))
      continue;
    auto stripped = std::regex_replace(remainder, reference, "");
    if (std::regex_search(stripped, std::regex("\\b" + name + "\\b")))
      continue;

    std::string table = "const float " + name + "[" + std::to_string(count) +
                        "] = float[" + std::to_string(count) + "](";
    for (size_t i = 0; i < values.size(); ++i)
      table += (i ? ", " : "") + values[i];
    table += ");";
    auto prefix = std::regex_replace(source.substr(0, begin), reference,
                                     name + "[$1]");
    auto suffix = std::regex_replace(source.substr(cursor), reference,
                                     name + "[$1]");
    source = prefix + table + suffix;
    position = prefix.size() + table.size();
  }
  return source;
}
}
