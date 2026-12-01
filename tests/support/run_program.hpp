// Runs a program of apps/ with bytes on standard input and collects exit code and output.
#pragma once

#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "support/bytes.hpp"

namespace irrtest {

class TempDir {
 public:
  TempDir() {
    std::string pattern = (std::filesystem::temp_directory_path() / "irr_test_XXXXXX").string();
    if (::mkdtemp(pattern.data()) == nullptr) fail_now("mkdtemp");
    path_ = pattern;
  }
  ~TempDir() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  [[nodiscard]] std::string file(const std::string& name) const { return (path_ / name).string(); }

 private:
  std::filesystem::path path_;
};

inline void write_file(const std::string& path, View bytes) {
  std::ofstream out(path, std::ios::binary);
  for (const std::byte b : bytes) out.put(static_cast<char>(std::to_integer<unsigned char>(b)));
}
inline std::string read_text(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
inline Bytes read_bytes(const std::string& path) {
  Bytes out;
  for (const char c : read_text(path)) out.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
  return out;
}
inline std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) out.push_back(line);
  return out;
}

struct Outcome {
  int exit_code;
  std::string out;
};
inline Outcome run(const std::string& program, const std::string& arguments, View input) {
  const TempDir dir;
  write_file(dir.file("in"), input);
  const std::string command =
      "'" + program + "' " + arguments + " < '" + dir.file("in") + "' > '" + dir.file("out") + "' 2> '" + dir.file("err") + "'";
  const int status = std::system(command.c_str());
  return {WIFEXITED(status) ? WEXITSTATUS(status) : -1, read_text(dir.file("out"))};
}

}  // namespace irrtest
