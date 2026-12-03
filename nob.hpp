// SPDX-License-Identifier: GPL-3.0-or-later
//
// nob.hpp: a tiny build helper, C++ flavoured take on the "no build" idea (build scripts written in the
// project's own language, bootstrapped with a single compiler invocation). POSIX, and Windows with MSYS2 CLANG64.
#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
#else
    #include <spawn.h>
    #include <sys/wait.h>
    #include <unistd.h>

extern char** environ;
#endif

namespace nob
{

    namespace fs = std::filesystem;

    enum class Level
    {
        Info,
        Warn,
        Error
    };

    template<typename... Args> void log(Level level, std::format_string<Args...> fmt, Args&&... args)
    {
        const char* tag = level == Level::Info ? "INFO" : level == Level::Warn ? "WARN" : "ERROR";
        std::fprintf(stderr, "[%s] %s\n", tag, std::format(fmt, std::forward<Args>(args)...).c_str());
    }

    /// An argv under construction. Paths are added with `.string()` so overloads stay unambiguous.
    struct Cmd
    {
        std::vector<std::string> args;

        Cmd& operator<<(std::string_view arg)
        {
            args.emplace_back(arg);
            return *this;
        }
        Cmd& append(const std::vector<std::string>& more)
        {
            args.insert(args.end(), more.begin(), more.end());
            return *this;
        }

        [[nodiscard]] std::string render() const
        {
            std::string out;
            for (const auto& a : args)
            {
                if (!out.empty())
                    out += ' ';
                out += a;
            }
            return out;
        }
    };

#ifdef _WIN32
    using Proc = HANDLE;

    /// One argument of a Windows command line, quoted so the C runtime of the child splits it back unchanged.
    /// See https://learn.microsoft.com/en-us/cpp/c-language/parsing-c-command-line-arguments
    [[nodiscard]] inline std::string quote_arg(std::string_view arg)
    {
        if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string_view::npos)
            return std::string(arg);
        std::string out = "\"";
        for (std::size_t i = 0;; ++i)
        {
            std::size_t backslashes = 0;
            for (; i < arg.size() && arg[i] == '\\'; ++i)
                ++backslashes;
            if (i == arg.size())
            {
                out.append(backslashes * 2, '\\'); // before the closing quote
                break;
            }
            if (arg[i] == '"')
                out.append(backslashes * 2 + 1, '\\');
            else
                out.append(backslashes, '\\');
            out += arg[i];
        }
        out += '"';
        return out;
    }
#else
    using Proc = pid_t;
#endif

    [[nodiscard]] inline std::optional<Proc> start(const Cmd& cmd)
    {
        if (cmd.args.empty())
            return std::nullopt;
        log(Level::Info, "CMD: {}", cmd.render());

#ifdef _WIN32
        std::string line;
        for (const auto& a : cmd.args)
        {
            if (!line.empty())
                line += ' ';
            line += quote_arg(a);
        }
        // A command line holds at most 32767 characters; a link of every object file runs past that. Then the
        // arguments go in a response file, which Clang reads with `@file`. Its paths take forward slashes, which
        // Windows takes as well, so the file reads the same whether the tool splits it the GNU or the Windows way.
        constexpr std::size_t kLongestLine = 30000;
        if (line.size() > kLongestLine)
        {
            static std::size_t made = 0;
            const fs::path rsp = fs::temp_directory_path() / std::format("nob-{}-{}.rsp", GetCurrentProcessId(), made++);
            std::string body;
            for (std::size_t i = 1; i < cmd.args.size(); ++i)
            {
                body += '"';
                for (const char c : cmd.args[i])
                    body += c == '\\' ? std::string_view("/") : c == '"' ? std::string_view("\\\"") : std::string_view(&c, 1);
                body += "\"\n";
            }
            std::FILE* file = std::fopen(rsp.string().c_str(), "wb");
            if (file == nullptr || std::fwrite(body.data(), 1, body.size(), file) != body.size() || std::fclose(file) != 0)
            {
                log(Level::Error, "cannot write {}", rsp.string());
                return std::nullopt;
            }
            // shortcut: the response file stays in the temp folder after the tool ends; delete it in `wait` if they pile up.
            line = quote_arg(cmd.args[0]) + ' ' + quote_arg("@" + rsp.string());
        }
        // CreateProcess searches PATH for the first word and adds ".exe", as posix_spawnp does for a bare name. It may
        // edit the command line in place, so it gets a writable string.
        STARTUPINFOA startup { };
        startup.cb = sizeof(startup); // the struct's own size, which Win32 asks every caller to set
        PROCESS_INFORMATION info { };
        if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &info))
        {
            log(Level::Error, "cannot start {}: {}", cmd.args[0], std::system_category().message(static_cast<int>(GetLastError()))); // c-api
            return std::nullopt;
        }
        CloseHandle(info.hThread);
        return info.hProcess;
#else
        std::vector<char*> argv;
        argv.reserve(cmd.args.size() + 1);
        for (const auto& a : cmd.args)
            argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);

        pid_t pid = 0;
        if (std::int32_t rc = posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ); rc != 0)
        {
            log(Level::Error, "cannot start {}: {}", cmd.args[0], std::strerror(rc));
            return std::nullopt;
        }
        return pid;
#endif
    }

    [[nodiscard]] inline bool wait(Proc pid)
    {
#ifdef _WIN32
        DWORD code = 0;
        const bool waited = WaitForSingleObject(pid, INFINITE) == WAIT_OBJECT_0 && GetExitCodeProcess(pid, &code);
        CloseHandle(pid);
        if (!waited)
        {
            log(Level::Error, "cannot wait for a process: error {}", GetLastError());
            return false;
        }
        if (code == 0)
            return true;
        log(Level::Error, "process exited with code {}", code);
        return false;
#else
        int status = 0; // c-api
        while (waitpid(pid, &status, 0) < 0)
        {
            if (errno != EINTR)
            {
                log(Level::Error, "waitpid failed: {}", std::strerror(errno));
                return false;
            }
        }
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
            return true;
        if (WIFEXITED(status))
            log(Level::Error, "process exited with code {}", WEXITSTATUS(status));
        else
            log(Level::Error, "process terminated by signal");
        return false;
#endif
    }

    [[nodiscard]] inline bool run(const Cmd& cmd)
    {
        auto pid = start(cmd);
        return pid && wait(*pid);
    }

    /// Processes running in parallel. `wait_all` always reaps every one, so a failure never leaves zombies.
    /// At most `limit` run at once (0 for no limit): `add` first waits for the oldest when that many run.
    class Procs
    {
    public:
        explicit Procs(std::size_t limit = 0)
            : limit_(limit)
        {
        }

        /// Waits until another process may start; call before starting it. Whichever process ends first makes the
        /// room, so one long compile does not hold back the rest.
        void make_room()
        {
            while (limit_ != 0 && pids_.size() >= limit_)
            {
                const auto ended = std::ranges::find(pids_, first_ended());
                const auto done = ended != pids_.end() ? ended : pids_.begin();
                ok_ = wait(*done) && ok_;
                pids_.erase(done);
            }
        }

        void add(Proc pid)
        {
            pids_.push_back(pid);
        }

        [[nodiscard]] bool wait_all()
        {
            bool ok = ok_;
            for (Proc pid : pids_)
                ok = wait(pid) && ok;
            pids_.clear();
            ok_ = true;
            return ok;
        }

    private:
        /// A process of ours that has ended, left for `wait` to reap; when none can be told, the oldest.
        [[nodiscard]] Proc first_ended()
        {
#ifdef _WIN32
            const DWORD count = static_cast<DWORD>(std::min<std::size_t>(pids_.size(), MAXIMUM_WAIT_OBJECTS));
            const DWORD index = WaitForMultipleObjects(count, pids_.data(), FALSE, INFINITE) - WAIT_OBJECT_0;
            return index < count ? pids_[index] : pids_.front();
#else
            siginfo_t info { };
            while (waitid(P_ALL, 0, &info, WEXITED | WNOWAIT) < 0)
            {
                if (errno != EINTR)
                    return pids_.front();
            }
            return info.si_pid;
#endif
        }

        std::size_t limit_ = 0;
        std::vector<Proc> pids_;
        bool ok_ = true;
    };

    /// True when `output` is missing or older than any input. A missing input counts as "rebuild".
    [[nodiscard]] inline bool needs_rebuild(const fs::path& output, std::span<const fs::path> inputs)
    {
        std::error_code ec;
        const auto out_time = fs::last_write_time(output, ec);
        if (ec)
            return true;
        for (const auto& in : inputs)
        {
            const auto in_time = fs::last_write_time(in, ec);
            if (ec)
            {
                log(Level::Warn, "cannot stat {}: {}", in.string(), ec.message());
                return true;
            }
            if (in_time > out_time)
                return true;
        }
        return false;
    }

    [[nodiscard]] inline bool mkdir_p(const fs::path& dir)
    {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec)
        {
            log(Level::Error, "cannot create {}: {}", dir.string(), ec.message());
            return false;
        }
        return true;
    }

    /// Recursively lists files under `dir` with extension `ext` (including the dot), sorted for stable output.
    [[nodiscard]] inline std::vector<fs::path> find_files(const fs::path& dir, std::string_view ext)
    {
        std::vector<fs::path> out;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        {
            if (it->is_regular_file() && it->path().extension() == ext)
                out.push_back(it->path());
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    /// Rebuilds the build script when its source is newer than the running binary, then re-executes it.
    /// Call first thing in main(). Needs to be started via a path (`./nob`), since it uses argv[0].
    inline void go_rebuild_urself(char** argv, const fs::path& source, std::span<const fs::path> extra_deps = { })
    {
        fs::path self = argv[0];
#ifdef _WIN32
        if (self.extension() != ".exe")
            self += ".exe"; // A shell starts it as ./nob
#endif

        std::vector<fs::path> deps { source };
        deps.insert(deps.end(), extra_deps.begin(), extra_deps.end());
        if (!needs_rebuild(self, deps))
            return;

        log(Level::Info, "rebuilding {}", self.string());
        fs::path old = self;
        old += ".old";
        std::error_code ec;
        fs::rename(self, old, ec);
        if (ec)
        {
            log(Level::Error, "cannot move {} aside: {}", self.string(), ec.message());
            std::exit(1);
        }

        const char* cxx = std::getenv("CXX");
        Cmd cmd;
        cmd << (cxx ? cxx : "clang++") << "-std=c++26" << "-o" << self.string() << source.string();
        if (!run(cmd))
        {
            fs::rename(old, self, ec);
            std::exit(1);
        }
        fs::remove(old, ec);

#ifdef _WIN32
        // Windows has no exec: the new binary runs as a child and its result is passed on.
        Cmd again;
        again << self.string();
        for (char** arg = argv + 1; *arg; ++arg)
            again << *arg;
        std::exit(run(again) ? 0 : 1);
#else
        execv(self.string().c_str(), argv);
        log(Level::Error, "cannot re-run {}: {}", self.string(), std::strerror(errno));
        std::exit(1);
#endif
    }

} // namespace nob
