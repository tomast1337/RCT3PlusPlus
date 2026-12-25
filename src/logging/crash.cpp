// SPDX-License-Identifier: GPL-3.0-or-later
#include "logging/crash.hpp"

#include "core/types.hpp"
#include "core/version.hpp"
#include "logging/log.hpp"

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstring> // sigabbrev_np
#include <string>

// libc++ (the Windows build) has no <stacktrace> yet: there the system walks the stack.
#if __has_include(<stacktrace>)
    #include <stacktrace>
#elif defined(_WIN32)
    #include <array>
    #include <filesystem>
    #include <format>
    #define WIN32_LEAN_AND_MEAN
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#endif

namespace rct3::logging
{

    namespace
    {
        std::string g_file; ///< Where the report is appended too; empty for none

        // strsignal and SIGBUS are POSIX only; UCRT has neither.
        const char* signal_name(int signal) // c-api
        {
#ifdef _WIN32
            switch (signal)
            {
                case SIGABRT:
                    return "SIGABRT";
                case SIGSEGV:
                    return "SIGSEGV";
                case SIGFPE:
                    return "SIGFPE";
                case SIGILL:
                    return "SIGILL";
                default:
                    return "unknown";
            }
#else
            return strsignal(signal);
#endif
        }

        void report(int signal) // c-api
        {
            // shortcut: formats and allocates inside the handler, which is not async-signal-safe; it may hang
            // instead of reporting when the heap itself is broken. Upgrade to a pre-allocated writer if it does.
            std::signal(signal, SIG_DFL);
#if __has_include(<stacktrace>)
            const std::string stack = std::to_string(std::stacktrace::current(1));
#elif defined(_WIN32)
            // shortcut: each frame as its module and offset, without names; upgrade to std::stacktrace when libc++
            // has it. The offset finds the function in a map or debug build of the same version.
            std::array<void*, 62> frames { };
            const u16 count = CaptureStackBackTrace(1, static_cast<DWORD>(frames.size()), frames.data(), nullptr);
            std::string stack;
            for (u16 i = 0; i < count; ++i)
            {
                HMODULE module = nullptr;
                std::array<char, MAX_PATH> name { };
                const auto address = reinterpret_cast<std::uintptr_t>(frames[i]);
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCSTR>(frames[i]), &module) && GetModuleFileNameA(module, name.data(), static_cast<DWORD>(name.size())) > 0)
                    stack += std::format("{:2}# {}+0x{:x}\n", i, std::filesystem::path(name.data()).filename().string(), address - reinterpret_cast<std::uintptr_t>(module));
                else
                    stack += std::format("{:2}# 0x{:x}\n", i, address);
            }
#else
            const std::string stack = "(not available in this build)";
#endif
            const std::string_view version = core::version();
            std::fprintf(stderr, "\nrct3++ %.*s: fatal signal %d (%s); stack:\n%s\n", static_cast<int>(version.size()), version.data(), signal, signal_name(signal), stack.c_str()); // c-api
            if (!g_file.empty())
            {
                if (std::FILE* out = std::fopen(g_file.c_str(), "a"))
                {
                    std::fprintf(out, "\nrct3++ %.*s: fatal signal %d (%s); stack:\n%s\n", static_cast<int>(version.size()), version.data(), signal, signal_name(signal), stack.c_str()); // c-api
                    std::fclose(out);
                }
                std::fprintf(stderr, "report appended to %s\n", g_file.c_str());
            }
            std::fflush(stderr);
            std::raise(signal);
        }
    } // namespace

    void install_crash_report(std::optional<const std::filesystem::path&> file)
    {
        g_file = file ? file->string() : std::string();
        for (const i32 signal : { SIGABRT, SIGSEGV, SIGFPE, SIGILL })
            std::signal(signal, report);
#ifdef SIGBUS
        std::signal(SIGBUS, report);
#endif
    }

    void check_failed(std::string_view condition, std::string_view message, std::source_location where)
    {
        logger("check").critical("{}:{}: {} failed: {}", where.file_name(), where.line(), condition, message);
        std::abort();
    }

} // namespace rct3::logging
