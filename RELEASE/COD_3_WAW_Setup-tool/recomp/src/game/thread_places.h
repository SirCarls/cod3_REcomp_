// cod3 - where in the programs' code a thread began and where it is now (Windows). The thread profiler names threads
// that have no name of their own with this.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace cod3 {

// An address of code as "file+0xoffset", which a build's symbols turn back into a function.
class CodePlace {
 public:
  static std::string Name(uintptr_t address) {
    HMODULE module = nullptr;
    if (!address || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                        reinterpret_cast<LPCWSTR>(address), &module))
      return {};
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(module, path, MAX_PATH - 1);
    char file[MAX_PATH * 3] = {};
    WideCharToMultiByte(CP_UTF8, 0, path, -1, file, sizeof file - 1, nullptr, nullptr);
    const std::string whole = file;
    char offset[32];
    std::snprintf(offset, sizeof offset, "+0x%llx",
                  static_cast<unsigned long long>(address - reinterpret_cast<uintptr_t>(module)));
    return whole.substr(whole.find_last_of("\\/") + 1) + offset;
  }
};

// Where a thread began: "ntdll.dll+0x1234". That tells a driver's thread from one of the program's own.
class ThreadStart {
 public:
  static std::string PlaceOf(DWORD id) { return CodePlace::Name(AddressOf(id)); }

 private:
  static uintptr_t AddressOf(DWORD id) {
    using QueryThreadFn = LONG(WINAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<QueryThreadFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
    constexpr int kStartAddress = 9;  // ThreadQuerySetWin32StartAddress
    HANDLE thread = query ? OpenThread(THREAD_QUERY_INFORMATION, FALSE, id) : nullptr;
    if (!thread) return 0;
    uintptr_t address = 0;
    const LONG status = query(thread, kStartAddress, &address, sizeof address, nullptr);
    CloseHandle(thread);
    return status >= 0 ? address : 0;
  }
};

// The calls a running thread is in, read while it stands still for a moment. A thread that began in the C runtime's
// thread starter shows its own code only here.
class ThreadCalls {
 public:
  // The innermost first: "ntdll.dll+0x12 < cod3mp.exe+0x345". Empty when the thread can't be read.
  static std::string Of(DWORD id) {
    Places places{};
    const size_t count = Walk(id, places);
    std::string text;
    for (size_t at = 0; at < count; ++at) text += (at ? " < " : "") + CodePlace::Name(places[at]);
    return text;
  }

 private:
  using Places = std::array<uintptr_t, 16>;

  // Nothing here may allocate while the thread stands still: it might hold the heap's lock.
  static size_t Walk(DWORD id, Places& places) {
    HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, id);
    if (!thread) return 0;
    size_t count = 0;
    if (SuspendThread(thread) != static_cast<DWORD>(-1)) {
      CONTEXT context{};
      context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
      if (GetThreadContext(thread, &context)) count = Unwind(context, places);
      ResumeThread(thread);
    }
    CloseHandle(thread);
    return count;
  }

  static size_t Unwind(CONTEXT& context, Places& places) {
    size_t count = 0;
    while (count < places.size() && context.Rip) {
      places[count++] = context.Rip;
      DWORD64 image = 0;
      const PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &image, nullptr);
      if (function) {
        void* handler_data = nullptr;
        DWORD64 frame = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context, &handler_data, &frame, nullptr);
      } else if (count == 1) {  // the innermost function uses no stack of its own: its return address is on top
        context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
        context.Rsp += sizeof(DWORD64);
      } else {
        break;
      }
    }
    return count;
  }
};

}  // namespace cod3
