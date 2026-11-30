#include "game_data.hpp"
#include <filesystem>
#include <fstream>
int main(int argc, char **argv) {
  if (argc != 3)
    return 2;
  auto game = GameData::load_exe(argv[1]);
  std::filesystem::create_directories(argv[2]);
  for (int id = 0; id < 676; ++id) {
    auto bytes = game.get_asset(id);
    std::ofstream f(std::filesystem::path(argv[2]) /
                        (std::to_string(id) + ".bin"),
                    std::ios::binary);
    f.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  }
  for (size_t i = 0; i < game.maps.size(); ++i) {
    auto bytes = game.maps[i].save();
    std::ofstream f(std::filesystem::path(argv[2]) /
                        (std::to_string(mapIds[i]) + ".map"),
                    std::ios::binary);
    f.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  }
}
