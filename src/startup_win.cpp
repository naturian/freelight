// SPDX-License-Identifier: MIT
#include "startup_win.h"

#include "common.h"

#include <appmodel.h>
#include <asyncinfo.h>
#include <inspectable.h>

#include <thread>

namespace {

constexpr wchar_t kTaskId[] = L"FreelightStartup";  // as in store/AppxManifest.xml
constexpr wchar_t kClass[] = L"Windows.ApplicationModel.StartupTask";

// From windows.applicationmodel.h, which not every compiler brings along.
enum TaskState : int { Disabled, DisabledByUser, Enabled, DisabledByPolicy, EnabledByPolicy, Unknown = -1 };

template <class T>
struct Operation : IInspectable {  // IAsyncOperation<T>
  virtual HRESULT STDMETHODCALLTYPE put_Completed(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Completed(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetResults(T*) = 0;
};
struct Task : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE RequestEnableAsync(Operation<int>**) = 0;
  virtual HRESULT STDMETHODCALLTYPE Disable() = 0;
  virtual HRESULT STDMETHODCALLTYPE get_State(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_TaskId(HSTRING*) = 0;
};
struct TaskStatics : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE GetForCurrentPackageAsync(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAsync(HSTRING, Operation<Task*>**) = 0;
};
const GUID kTaskStatics = {0xee5b60bd, 0xa148, 0x41a7, {0xb2, 0x6e, 0xe8, 0xb8, 0x8a, 0x1e, 0x62, 0xf8}};
const GUID kAsyncInfo = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

using CreateStringFn = HRESULT(WINAPI*)(const wchar_t*, UINT32, HSTRING*);
using DeleteStringFn = HRESULT(WINAPI*)(HSTRING);
using GetFactoryFn = HRESULT(WINAPI*)(HSTRING, REFIID, void**);

template <class F>
F Get(HMODULE dll, const char* name) {
  return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
}

// Waits for the result, two seconds at most.
template <class T>
bool Await(Operation<T>* op, T* result) {
  IAsyncInfo* info = nullptr;
  if (FAILED(op->QueryInterface(kAsyncInfo, reinterpret_cast<void**>(&info)))) return false;
  AsyncStatus status = AsyncStatus(0);  // Started
  for (int i = 0; i < 400 && SUCCEEDED(info->get_Status(&status)) && int(status) == 0; ++i) Sleep(5);
  info->Release();
  return int(status) == 1 && SUCCEEDED(op->GetResults(result));
}

enum class Wish { Look, On, Off };

// Runs on a thread of its own: the window's thread must not wait for Windows Runtime calls.
TaskState Ask(Wish wish) {
  const HMODULE dll = LoadLibraryExW(L"combase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!dll) return Unknown;
  const auto createString = Get<CreateStringFn>(dll, "WindowsCreateString");
  const auto deleteString = Get<DeleteStringFn>(dll, "WindowsDeleteString");
  const auto getFactory = Get<GetFactoryFn>(dll, "RoGetActivationFactory");
  if (!createString || !deleteString || !getFactory) return Unknown;
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return Unknown;

  int state = Unknown;
  HSTRING cls = nullptr, id = nullptr;
  TaskStatics* statics = nullptr;
  Operation<Task*>* finding = nullptr;
  Task* task = nullptr;
  HRESULT hr = createString(kClass, UINT32(wcslen(kClass)), &cls);
  if (SUCCEEDED(hr)) hr = createString(kTaskId, UINT32(wcslen(kTaskId)), &id);
  if (SUCCEEDED(hr)) hr = getFactory(cls, kTaskStatics, reinterpret_cast<void**>(&statics));
  if (SUCCEEDED(hr)) hr = statics->GetAsync(id, &finding);
  if (SUCCEEDED(hr) && Await(finding, &task) && task) {
    if (wish == Wish::Off) hr = task->Disable();
    if (wish == Wish::On) {
      Operation<int>* enabling = nullptr;
      hr = task->RequestEnableAsync(&enabling);
      if (SUCCEEDED(hr)) {
        int answer = 0;
        Await(enabling, &answer);
        enabling->Release();
      }
    }
    if (FAILED(task->get_State(&state))) state = Unknown;
    task->Release();
  }
  if (state == Unknown || FAILED(hr)) Log("startup task: no answer (0x%08lx)", static_cast<unsigned long>(hr));
  if (finding) finding->Release();
  if (statics) statics->Release();
  deleteString(id);
  deleteString(cls);
  CoUninitialize();
  return TaskState(state);
}

TaskState AskAndWait(Wish wish) {
  TaskState state = Unknown;
  std::thread([&] { state = Ask(wish); }).join();
  return state;
}

bool On(int state) { return state == Enabled || state == EnabledByPolicy; }

std::atomic<int> g_state{Unknown};
std::atomic<ULONGLONG> g_asked{0};

}  // namespace

bool Packaged() {
  static const bool packaged = [] {
    UINT32 length = 0;
    return GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
  }();
  return packaged;
}

// The settings window asks for this whenever it draws, so the answer may be a few seconds old.
bool StartupTaskEnabled() {
  const ULONGLONG now = GetTickCount64();
  if (!g_asked) {
    g_asked = now;
    g_state = AskAndWait(Wish::Look);
  } else if (now - g_asked > 3000) {
    g_asked = now;
    std::thread([] { g_state = Ask(Wish::Look); }).detach();
  }
  return On(g_state);
}

bool SetStartupTask(bool on) {
  g_state = AskAndWait(on ? Wish::On : Wish::Off);
  g_asked = GetTickCount64();
  return On(g_state) == on;
}
