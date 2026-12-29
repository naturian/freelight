// SPDX-License-Identifier: MIT
// Reads and writes settings.ini where Windows does not do it for us. Lines it does not know,
// comments and the order of everything stay as they are.
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>

#include "common.h"

namespace {
std::string Trim(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

std::vector<std::string> ReadLines(const std::string& file) {
  std::vector<std::string> lines;
  FILE* f = fopen(file.c_str(), "rb");
  if (!f) return lines;
  std::string all;
  char buf[4096];
  for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) all.append(buf, n);
  fclose(f);
  if (all.compare(0, 3, "\xEF\xBB\xBF") == 0) all.erase(0, 3);
  size_t at = 0;
  while (at < all.size()) {
    size_t end = all.find('\n', at);
    if (end == std::string::npos) end = all.size();
    std::string l = all.substr(at, end - at);
    if (!l.empty() && l.back() == '\r') l.pop_back();
    lines.push_back(l);
    at = end + 1;
  }
  return lines;
}

bool IsSection(const std::string& line, std::string* name) {
  const std::string t = Trim(line);
  if (t.size() < 2 || t.front() != '[' || t.back() != ']') return false;
  *name = Trim(t.substr(1, t.size() - 2));
  return true;
}

// Index of the line with this key, or -1. insert: where a new key of the section belongs
// (after its last line with content), or -1 if there is no such section.
int Find(const std::vector<std::string>& lines, const std::string& section, const std::string& key,
         std::string* value, int* insert) {
  bool in = false;
  if (insert) *insert = -1;
  for (int i = 0; i < int(lines.size()); ++i) {
    std::string name;
    if (IsSection(lines[i], &name)) {
      if (in) return -1;  // like Windows: only the first section of that name counts
      in = _stricmp(name.c_str(), section.c_str()) == 0;
      if (in && insert) *insert = i + 1;
      continue;
    }
    if (!in) continue;
    const std::string t = Trim(lines[i]);
    if (t.empty()) continue;
    if (insert) *insert = i + 1;
    const size_t eq = t.find('=');
    if (t[0] == ';' || eq == std::string::npos) continue;
    if (_stricmp(Trim(t.substr(0, eq)).c_str(), key.c_str()) != 0) continue;
    if (value) *value = Trim(t.substr(eq + 1));
    return i;
  }
  return -1;
}
}  // namespace

DWORD GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* fallback,
                               wchar_t* out, DWORD size, const wchar_t* file) {
  if (!size) return 0;
  std::string v;
  std::wstring w = fallback ? fallback : L"";
  if (Find(ReadLines(Narrow(file)), Narrow(section), Narrow(key), &v, nullptr) >= 0) {
    if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
      v = v.substr(1, v.size() - 2);
    w = Widen(v);
  }
  if (w.size() >= size) w.resize(size - 1);
  wcscpy(out, w.c_str());
  return DWORD(w.size());
}

UINT GetPrivateProfileIntW(const wchar_t* section, const wchar_t* key, int fallback, const wchar_t* file) {
  std::string v;
  if (Find(ReadLines(Narrow(file)), Narrow(section), Narrow(key), &v, nullptr) < 0) return UINT(fallback);
  return UINT(int(strtol(v.c_str(), nullptr, 10)));
}

bool WritePrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* value,
                                const wchar_t* file) {
  if (!section || !key || !value) return true;  // nothing is cached here
  const std::string sec = Narrow(section), k = Narrow(key);
  std::string path = Narrow(file);
  if (char* real = realpath(path.c_str(), nullptr)) {  // a link stays one (dotfiles repositories)
    path = real;
    free(real);
  }
  std::vector<std::string> lines = ReadLines(path);
  const std::string line = k + "=" + Narrow(value);
  int insert = -1;
  const int at = Find(lines, sec, k, nullptr, &insert);
  if (at >= 0) {
    if (lines[size_t(at)] == line) return true;
    lines[size_t(at)] = line;
  } else if (insert >= 0) {
    lines.insert(lines.begin() + insert, line);
  } else {
    if (!lines.empty() && !Trim(lines.back()).empty()) lines.push_back("");
    lines.push_back("[" + sec + "]");
    lines.push_back(line);
  }
  // Write a new file and swap it in: a crash or a full disk never costs the settings.
  const std::string tmp = path + ".new";
  FILE* f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = true;
  for (const std::string& l : lines) ok = fputs(l.c_str(), f) >= 0 && fputc('\n', f) != EOF && ok;
  ok = fflush(f) == 0 && ok;
  ok = fclose(f) == 0 && ok;
  if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  return true;
}
#endif
