// A file system in memory that can be told to fail.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>
struct FakeFs;
struct File {
  FakeFs* fs = nullptr; std::string path; bool dir = false, write_ = false; std::vector<std::string> list; size_t at = 0;
  explicit operator bool() const { return fs; }
  bool isDirectory() const { return dir; }
  size_t size() const; size_t read(uint8_t* b, size_t n); size_t write(const uint8_t* b, size_t n);
  void close() {}
  const char* name() const { return path.c_str() + path.rfind('/') + 1; }
  File openNextFile();
};
struct FakeFs {
  std::map<std::string, std::string> files; bool mountable = false, mounted = false, hasDir = false; int formats = 0; size_t space = 1 << 20;
  bool begin(bool format) { if (!mountable && format) { formats++; files.clear(); hasDir = false; mountable = true; } return mounted = mountable; }
  bool exists(const char* p) { return std::string(p) == "/n" ? hasDir : files.count(p); }
  bool mkdir(const char*) { return hasDir = true; }
  File open(const char* p, const char* mode = "r") {
    File f; f.path = p;
    if (f.path == "/n") { if (!hasDir) return f; f.dir = true; f.fs = this; for (auto& x : files) if (!x.first.rfind("/n/", 0)) f.list.push_back(x.first); return f; }
    if (*mode == 'w') { files[p] = ""; f.write_ = true; } else if (!files.count(p)) return f;
    f.fs = this; return f;
  }
  bool rename(const char* a, const char* b) { if (!files.count(a)) return false; files[b] = files[a]; files.erase(a); return true; }
  bool remove(const char* p) { return files.erase(p); }
};
extern FakeFs LittleFS;
inline size_t File::size() const { return fs->files[path].size(); }
inline size_t File::read(uint8_t* b, size_t n) { auto& s = fs->files[path]; n = std::min(n, s.size()); memcpy(b, s.data(), n); return n; }
inline size_t File::write(const uint8_t* b, size_t n) { n = std::min(n, fs->space); fs->files[path].append((const char*)b, n); return n; }
inline File File::openNextFile() { return at < list.size() ? fs->open(list[at++].c_str()) : File(); }
