// SPDX-License-Identifier: MIT
#include "common.h"

#include <cstdarg>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <ctime>
#endif
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

int g_german = -1;

#ifdef _WIN32
bool German() {
  if (g_german < 0) g_german = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_GERMAN ? 1 : 0;
  return g_german == 1;
}

std::wstring AppDataDir(bool roaming) {
  PWSTR base = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(roaming ? FOLDERID_RoamingAppData : FOLDERID_LocalAppData, 0,
                                     nullptr, &base))) {
    dir = base;
    CoTaskMemFree(base);
  } else {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    dir = tmp;
  }
  dir += L"\\Freelight";
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir;
}
#else
bool German() {
#ifdef __APPLE__
  if (g_german < 0) {
    g_german = 0;
    if (CFArrayRef langs = CFLocaleCopyPreferredLanguages()) {
      if (CFArrayGetCount(langs) > 0 &&
          CFStringHasPrefix(static_cast<CFStringRef>(CFArrayGetValueAtIndex(langs, 0)), CFSTR("de")))
        g_german = 1;
      CFRelease(langs);
    }
  }
#endif
  if (g_german < 0) {
    const char* lang = "";
    for (const char* v : {"LC_ALL", "LC_MESSAGES", "LANG"})
      if (!*lang && getenv(v)) lang = getenv(v);
    g_german = strncmp(lang, "de", 2) == 0 ? 1 : 0;
  }
  return g_german == 1;
}

static std::string DirName(bool roaming) {
  const char* home = getenv("HOME");
#ifdef __APPLE__
  std::string dir = std::string(home ? home : "/tmp") + (roaming ? "/Library/Application Support" : "/Library/Logs");
  dir += "/Freelight";
#else
  const char* xdg = getenv(roaming ? "XDG_CONFIG_HOME" : "XDG_STATE_HOME");
  std::string dir = xdg && *xdg == '/' ? xdg : std::string(home ? home : "/tmp") + (roaming ? "/.config" : "/.local/state");
  dir += "/freelight";
#endif
  return dir;
}

std::wstring AppDataDir(bool roaming) {
  const std::string dir = DirName(roaming);
  for (size_t at = 1; at != std::string::npos;) {  // and the folders above it
    at = dir.find('/', at + 1);
    mkdir(dir.substr(0, at).c_str(), 0700);
  }
  return Widen(dir);
}

std::wstring Widen(const std::string& s) {
  std::wstring w;
  for (size_t i = 0; i < s.size();) {
    const uint8_t c = uint8_t(s[i]);
    const int len = c < 0x80 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : c >> 3 == 30 ? 4 : 0;
    uint32_t v = len == 1 ? c : len ? c & (0x7F >> len) : 0xFFFD;
    bool good = len > 0 && i + size_t(len) <= s.size();
    for (int k = 1; good && k < len; ++k) {
      good = (uint8_t(s[i + size_t(k)]) & 0xC0) == 0x80;
      v = v << 6 | (uint8_t(s[i + size_t(k)]) & 0x3F);
    }
    w += wchar_t(good ? v : 0xFFFD);
    i += good ? size_t(len) : 1;
  }
  return w;
}

std::string Narrow(const std::wstring& w) {
  std::string s;
  for (wchar_t ch : w) {
    const uint32_t v = uint32_t(ch);
    if (v < 0x80) {
      s += char(v);
    } else if (v < 0x800) {
      s += char(0xC0 | v >> 6);
      s += char(0x80 | (v & 0x3F));
    } else if (v < 0x10000) {
      s += char(0xE0 | v >> 12);
      s += char(0x80 | (v >> 6 & 0x3F));
      s += char(0x80 | (v & 0x3F));
    } else {
      s += char(0xF0 | (v >> 18 & 7));
      s += char(0x80 | (v >> 12 & 0x3F));
      s += char(0x80 | (v >> 6 & 0x3F));
      s += char(0x80 | (v & 0x3F));
    }
  }
  return s;
}
#endif

#ifdef FREELIGHT_LOG
void RemoveOldLog() {}

static std::mutex g_logMutex;
static FILE* g_logFile = nullptr;

void LogInit() {
  std::lock_guard<std::mutex> lock(g_logMutex);
  if (g_logFile) return;
  // Keep the log small: start over when it grows past 1 MB.
#ifdef _WIN32
  std::wstring path = AppDataDir(false) + L"\\freelight.log";
  WIN32_FILE_ATTRIBUTE_DATA fad{};
  bool big = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) &&
             (fad.nFileSizeHigh > 0 || fad.nFileSizeLow > 1024 * 1024);
  g_logFile = _wfopen(path.c_str(), big ? L"wb" : L"ab");
#else
  const std::string path = Narrow(AppDataDir(false)) + "/freelight.log";
  struct stat st {};
  g_logFile = fopen(path.c_str(), stat(path.c_str(), &st) == 0 && st.st_size > 1024 * 1024 ? "wb" : "ab");
#endif
}

void Log(const char* fmt, ...) {
  char msg[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof msg, fmt, ap);
  va_end(ap);
  char line[1200];
#ifdef _WIN32
  SYSTEMTIME st;
  GetLocalTime(&st);
  snprintf(line, sizeof line, "[%02d:%02d:%02d.%03d] %s\n", st.wHour, st.wMinute, st.wSecond,
           st.wMilliseconds, msg);
  OutputDebugStringA(line);
#else
  timespec now{};
  clock_gettime(CLOCK_REALTIME, &now);
  tm t{};
  localtime_r(&now.tv_sec, &t);
  snprintf(line, sizeof line, "[%02d:%02d:%02d.%03d] %s\n", t.tm_hour, t.tm_min, t.tm_sec,
           int(now.tv_nsec / 1000000), msg);
#endif
  std::lock_guard<std::mutex> lock(g_logMutex);
  if (g_logFile) {
    fputs(line, g_logFile);
    fflush(g_logFile);
  }
}
#else
void RemoveOldLog() {
#ifdef _WIN32
  DeleteFileW((AppDataDir(false) + L"\\freelight.log").c_str());
#else
  const std::string dir = DirName(false);
  unlink((dir + "/freelight.log").c_str());
  rmdir(dir.c_str());  // does nothing if something else is in there
#endif
}
#endif
