// SPDX-License-Identifier: GPL-3.0-or-later
//
// Build script. Bootstrap once with:  clang++ -std=c++26 -o nob nob.cpp
//
//   ./nob [build|test|clean] [--release] [--sanitize] [--no-tools] [--filter TEXT] [-- TEST_ARGS...]
//   ./nob app|run [--release] [-- APP_ARGS...]    graphical viewer (needs Vulkan, slangc and, on
//                                                 Linux, the X11, Wayland and xkbcommon headers)
//   ./nob script [FILE.ts|FILE.js] [-- APP_ARGS...] runs the viewer with the script FILE, or each of
//                                                 scripts/tests; TypeScript compiles with tsc (npm install -g
//                                                 typescript) first. Reports: build/scripts/report/NAME/
//   ./nob fuzz [TARGET] [--seconds N]
//   ./nob tidy [FILE...]                          writes the compile database, then runs clang-tidy over FILEs, or
//                                                 over src, tools, fuzz and app (app needs slangc)
//   ./nob format [--check]                        clang-format our sources (never third_party/), Prettier the
//                                                 scripts (needs npx); --check also fails on bare int/long
//   ./nob fetch                                   downloads optional assets (the fallback font) into downloads/
//   ./nob package                                 release build of the viewer and the tools, packed for players
//                                                 into build/dist/ (as the release workflow publishes them)
//
// The audio module (src/audio/, vendored miniaudio) is compiled into the tests and the tools that use it
// only. It needs no audio device or system audio package.
//
// Platform files: a source whose name (up to its first dot) ends in _windows is built only when nob itself is
// built for Windows (Media Foundation), one ending in _linux only on Linux, and one ending in _ffmpeg only when not
// on Windows; Windows skips the FFmpeg cut and needs no FFmpeg download.
//
// -j N (or --jobs N) limits how many compilers run at once, to keep a build from taking the whole machine;
// without it, NOB_JOBS does the same, and by default there is one per core, fewer when memory is short.
//
// Environment: CXX overrides the compiler (default clang++; nob passes Clang's flags), CC the C compiler for vendored
// C code (default: CXX without its ++).
// CLANGFORMAT and CLANGTIDY override the clang-format and clang-tidy binaries.
#include "nob.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <future>
#include <iterator>
#include <ranges>
#include <semaphore>
#include <thread>

using namespace nob;

namespace
{

    // Where everything we generate goes. Git-ignored. Each mode gets its own subdirectory so objects built
    // with different flags never mix.
    const fs::path kBuildDir = "build";

    struct Config
    {
        std::string mode; // "debug", "release", "asan" or "fuzz"
        std::string cxx;
        std::vector<std::string> compile_flags;
        std::vector<std::string> link_flags;
        std::size_t jobs = 1;       // Compilers run at once
        bool database_only = false; // Write compile_commands.json without compiling or linking, for clang-tidy

        [[nodiscard]] fs::path out_dir() const
        {
            return kBuildDir / mode;
        }
        [[nodiscard]] fs::path obj_dir() const
        {
            return out_dir() / "obj";
        }
        [[nodiscard]] fs::path test_binary() const
        {
            return out_dir() / "rct3_tests";
        }
    };

    // Memory a compiler may take on our heaviest files, with room to spare: about 2.5 GB was measured.
    constexpr std::size_t kJobKilobytes = 3 * 1024 * 1024;

    // How many compilers run at once: `-j N` on the command line, else NOB_JOBS, else one per core, but no more
    // than the available memory holds, so a build cannot run the machine out of memory.
    std::size_t job_count(std::int32_t asked)
    {
        if (asked > 0)
            return static_cast<std::size_t>(asked);
        if (const char* env = std::getenv("NOB_JOBS"); env && std::atoi(env) > 0)
            return static_cast<std::size_t>(std::atoi(env));
        std::size_t jobs = std::max<std::size_t>(1, std::thread::hardware_concurrency());
        // shortcut: Linux only (/proc/meminfo); elsewhere one per core, upgrade if we build on other systems.
        std::ifstream meminfo("/proc/meminfo");
        std::string key;
        std::size_t kilobytes = 0;
        while (meminfo >> key >> kilobytes)
        {
            if (key == "MemAvailable:")
                return std::clamp<std::size_t>(kilobytes / kJobKilobytes, 1, jobs);
            meminfo.ignore(64, '\n');
        }
        return jobs;
    }

    // What sets Windows apart for the paths nob builds: programs end in .exe (the linker adds it to the name it is
    // given), and PATH is split by semicolons, as its folders hold a drive's colon.
#ifdef _WIN32
    constexpr std::string_view kExe = ".exe";
    constexpr char kPathSeparator = ';';
#else
    constexpr std::string_view kExe = "";
    constexpr char kPathSeparator = ':';
#endif

    // Whether `program` is on PATH.
    bool on_path(std::string_view program)
    {
        const char* path = std::getenv("PATH");
        for (const auto dir : std::views::split(std::string_view(path ? path : ""), kPathSeparator))
        {
            std::error_code error;
            if (fs::exists(fs::path(std::string_view(dir)) / std::format("{}{}", program, kExe), error))
                return true;
        }
        return false;
    }

    Config make_config(bool release, bool sanitize, bool fuzz, std::size_t jobs)
    {
        const char* cxx = std::getenv("CXX");
        Config c;
        c.jobs = jobs;
        c.cxx = cxx ? cxx : "clang++";
        // Off: braces left out around a unit wrapper (`Money { 5 }` in a larger aggregate) and designated
        // initializers that skip members, which keep their defaults; both are how this code is written.
        // -ffp-contract=off: a*b+c stays a multiply and an add, never fused into one instruction where the target
        // has one and not where it does not, so the simulation rounds the same on every machine. Never -ffast-math.
        c.compile_flags = { "-std=c++26", "-Wall", "-Wextra", "-Wpedantic", "-Wno-missing-braces", "-Wno-missing-designated-field-initializers", "-ffp-contract=off", "-Isrc", "-isystem", "third_party" };

        if (fuzz)
        {
            // libFuzzer: objects get coverage instrumentation, the link adds the driver.
            c.mode = "fuzz";
            c.compile_flags.insert(c.compile_flags.end(), { "-O1", "-g", "-fsanitize=fuzzer-no-link,address,undefined", "-fno-omit-frame-pointer" });
            c.link_flags = { "-fsanitize=fuzzer,address,undefined" };
        }
        else if (sanitize)
        {
            c.mode = "asan";
            const std::vector<std::string> san = { "-fsanitize=address,undefined", "-fno-omit-frame-pointer" };
            // Line tables are all a sanitizer report needs; full debug info only slows the build and the link.
            c.compile_flags.insert(c.compile_flags.end(), { "-O1", "-g1" });
            c.compile_flags.insert(c.compile_flags.end(), san.begin(), san.end());
            c.link_flags = san;
        }
        else if (release)
        {
            c.mode = "release";
            c.compile_flags.insert(c.compile_flags.end(), { "-O2", "-DNDEBUG" });
            // The C++ runtime goes in the binary, so it runs on systems whose own is older than the compiler's.
            c.link_flags.insert(c.link_flags.end(), { "-static-libstdc++", "-static-libgcc" });
#ifdef _WIN32
            c.link_flags.push_back("-static"); // MinGW's thread library too, so a package needs no DLL beside the .exe
#endif
        }
        else
        {
            c.mode = "debug";
            // -Og keeps it debuggable at a fraction of -O0's cost; the park was too slow to play at -O0.
            c.compile_flags.insert(c.compile_flags.end(), { "-Og", "-g" });
        }
        // LLVM's linker, when there is one, links several times faster than the default.
        if (on_path("ld.lld"))
            c.link_flags.push_back("-fuse-ld=lld");
        return c;
    }

    // One entry of compile_commands.json.
    struct CompileEntry
    {
        fs::path file;
        std::vector<std::string> args;
    };

    // src/ovl/ovl.cpp -> build/<mode>/obj/src_ovl_ovl.o
    fs::path object_path(const Config& cfg, const fs::path& source)
    {
        std::string name = fs::path(source).replace_extension().generic_string();
        std::ranges::replace(name, '/', '_');
        return cfg.obj_dir() / std::format("{}.o", name);
    }

    Cmd compile_cmd(const Config& cfg, const fs::path& source, const fs::path& object)
    {
        Cmd cmd;
        cmd << cfg.cxx;
        cmd.append(cfg.compile_flags);
        fs::path depfile = object;
        depfile.replace_extension(".d");
        // -MD, not -MMD: the headers under -isystem (third_party/, the standard library) are listed too.
        cmd << "-MD" << "-MF" << depfile.string() << "-c" << source.string() << "-o" << object.string();
        return cmd;
    }

    // Whether `cmd` differs from the command `object` was last made with (its flags, or the compiler), which is kept
    // beside it; then the object is removed, so a failed compile leaves nothing that looks up to date, and `cmd` kept.
    bool command_changed(const fs::path& object, const Cmd& cmd)
    {
        fs::path kept = object;
        kept += ".cmd";
        std::string text;
        for (const std::string& arg : cmd.args)
            text += std::format("{}\n", arg);
        std::string previous;
        if (std::ifstream in(kept); in)
            previous.assign(std::istreambuf_iterator<char>(in), { });
        if (previous == text)
            return false;
        std::error_code ec;
        fs::remove(object, ec);
        std::ofstream(kept) << text;
        return true;
    }

    // The files the compiler said `object` was made from, in the depfile it wrote next to it; none when it has
    // not written one yet.
    std::vector<fs::path> depfile_inputs(const fs::path& object)
    {
        fs::path depfile = object;
        depfile.replace_extension(".d");
        std::ifstream in(depfile);
        std::vector<fs::path> inputs;
        std::string word;
        std::string rest;
        // "object.o: source.cpp header.hpp \" and so on; a space in a path is written "\ ".
        while (in >> word)
        {
            while (word.size() > 1 && word.ends_with('\\') && in >> rest)
            {
                word.back() = ' ';
                word += rest;
            }
            if (word != "\\" && !word.ends_with(':'))
                inputs.emplace_back(word);
        }
        return inputs;
    }

    // Starts compiling sources in `procs`, which runs at most cfg.jobs at once; `procs.wait_all()` waits for them.
    // Objects are rebuilt when the source or a header it includes is newer, or their command changed. False when a
    // compiler could not start.
    bool compile(const Config& cfg, const std::vector<fs::path>& sources, std::vector<fs::path>& objects, std::vector<CompileEntry>& database, Procs& procs)
    {
        bool ok = true;
        for (const auto& source : sources)
        {
            const fs::path object = object_path(cfg, source);
            objects.push_back(object);

            const Cmd cmd = compile_cmd(cfg, source, object);
            database.push_back({ source, cmd.args });
            if (cfg.database_only)
                continue;

            const bool changed = command_changed(object, cmd);
            const std::vector<fs::path> deps = depfile_inputs(object);
            if (!changed && !deps.empty() && !needs_rebuild(object, deps))
                continue;

            procs.make_room();
            if (auto pid = start(cmd))
                procs.add(*pid);
            else
                ok = false;
        }
        return ok;
    }

#ifdef _WIN32
    // An object that makes UTF-8 the code page of the program it is linked into (Windows 10 1903 and later), from
    // an application manifest windres compiles. std::filesystem takes narrow text as UTF-8 on Windows, while
    // main's arguments, getenv and fopen use the code page; with the two alike, a path outside ASCII (a user
    // folder with an accent in its name) goes between them unchanged.
    std::optional<fs::path> utf8_code_page_object(const Config& cfg)
    {
        const fs::path object = cfg.obj_dir() / "utf8_code_page.o";
        if (fs::exists(object))
            return object;
        const fs::path gen_dir = cfg.out_dir() / "gen";
        if (!mkdir_p(gen_dir) || !mkdir_p(cfg.obj_dir()))
            return std::nullopt;
        const fs::path manifest = gen_dir / "utf8_code_page.manifest";
        const fs::path script = gen_dir / "utf8_code_page.rc";
        std::ofstream(manifest) << R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity type="win32" name="rct3pp" version="1.0.0.0"/>
  <application>
    <windowsSettings>
      <activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage>
    </windowsSettings>
  </application>
</assembly>
)";
        // Resource 1 of type 24: the manifest Windows reads when it starts a program.
        std::ofstream(script) << std::format("1 24 \"{}\"\n", fs::absolute(manifest).generic_string());
        Cmd cmd;
        cmd << "windres" << "-i" << script.string() << "-O" << "coff" << "-o" << object.string();
        if (!run(cmd))
            return std::nullopt;
        return object;
    }
#endif

    // Links `objects` into `output`. The object list and the link flags are remembered next to the output so that
    // removing a source file (which leaves every remaining object older than the binary) or changing a flag still
    // triggers a relink.
    bool link(const Config& cfg, const fs::path& output, const std::vector<fs::path>& objects)
    {
        if (cfg.database_only)
            return true;
        fs::path list_file = output;
        list_file += ".objects";

        std::string list = std::format("{}\n", cfg.cxx);
        for (const std::string& flag : cfg.link_flags)
            list += std::format("{}\n", flag);
        for (const auto& o : objects)
            list += std::format("{}\n", o.string());

        std::string previous;
        if (std::ifstream in(list_file); in)
            previous.assign(std::istreambuf_iterator<char>(in), { });

        if (previous == list && !needs_rebuild(std::format("{}{}", output.string(), kExe), objects))
            return true;

        Cmd cmd;
        cmd << cfg.cxx;
        cmd << "-o" << output.string();
        for (const auto& o : objects)
            cmd << o.string();
#ifdef _WIN32
        const std::optional<fs::path> code_page = utf8_code_page_object(cfg);
        if (!code_page)
            return false;
        cmd << code_page->string();
#endif
        cmd.append(cfg.link_flags); // After the objects: an import or static library only serves what comes before it
#ifndef _WIN32
        cmd << "-lstdc++exp"; // std::stacktrace; a static library, so after the objects
#endif
        if (!run(cmd))
            return false;

        std::ofstream(list_file) << list;
        return true;
    }

    std::string json_escape(std::string_view s)
    {
        std::string out;
        for (char c : s)
        {
            if (c == '"' || c == '\\')
                out += '\\';
            out += c;
        }
        return out;
    }

    void write_compile_commands(const std::vector<CompileEntry>& database)
    {
        const fs::path cwd = fs::current_path();
        std::ofstream out(kBuildDir / "compile_commands.json");
        out << "[\n";
        for (std::size_t i = 0; i < database.size(); ++i)
        {
            const auto& e = database[i];
            out << "  {\"directory\": \"" << json_escape(cwd.string()) << "\", \"file\": \"" << json_escape(e.file.string()) << "\", \"arguments\": [";
            for (std::size_t j = 0; j < e.args.size(); ++j)
            {
                out << (j ? ", " : "") << '"' << json_escape(e.args[j]) << '"';
            }
            out << "]}" << (i + 1 < database.size() ? "," : "") << "\n";
        }
        out << "]\n";
    }

    // The audio module (src/audio/, and the movies in src/video/) is its own target: it pulls in vendored
    // miniaudio, the FFmpeg cut and their link flags, so the core library and the fuzz targets that do not need
    // it build without it. Tools and fuzz targets that include "audio/..." or "video/...", the viewer and the
    // test binary link it. It needs no audio device (miniaudio loads backends at run time, and the tests
    // use its offline mode), only -ldl -lpthread -lm.
    bool is_audio_source(const fs::path& p)
    {
        return p.generic_string().starts_with("src/audio/") || p.generic_string().starts_with("src/video/");
    }

    // Files under assets/ are built into every binary, so the program ships as one file. A generated source
    // holds each with #embed and a table by path (relative to assets/, slashes forward); src/assets/
    // embedded_files.hpp reads it. The source is written again when the list changes or a file is newer.
    const fs::path kAssetsDir = "assets";

    std::optional<fs::path> generate_embedded_assets(const Config& cfg)
    {
        const fs::path gen_dir = cfg.out_dir() / "gen";
        if (!mkdir_p(gen_dir))
            return std::nullopt;
        const fs::path output = gen_dir / "embedded_assets.cpp";

        std::vector<fs::path> files;
        if (fs::is_directory(kAssetsDir))
        {
            for (const auto& entry : fs::recursive_directory_iterator(kAssetsDir))
            {
                if (entry.is_regular_file())
                    files.push_back(entry.path());
            }
        }
        // By the path the table is searched with.
        std::ranges::sort(files, { }, [](const fs::path& f) { return fs::relative(f, kAssetsDir).generic_string(); });

        // Clang still calls #embed an extension in C++, though C++26 has it.
        std::string text = "// Generated by nob from assets/. Do not edit.\n#include \"assets/embedded_files.hpp\"\n\n#pragma clang diagnostic ignored \"-Wc23-extensions\"\n\nnamespace rct3::assets\n{\n    namespace\n    {\n";
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            // A compiler cache does not see the file behind #embed, so its contents' hash goes in the source: a
            // changed file then changes the source and is never served from an old cache entry.
            std::ifstream in(files[i], std::ios::binary);
            const std::string bytes { std::istreambuf_iterator<char>(in), { } };
            // A zero after the bytes keeps empty files legal; it is not counted in the size.
            text += std::format("        // {:016x}\n        constexpr unsigned char kFile{}[] = {{\n#embed \"{}\" suffix(, )\n            0 }};\n", std::hash<std::string> { }(bytes), i, json_escape(fs::absolute(files[i]).generic_string()));
        }
        text += std::format("    }} // namespace\n\n    std::span<const EmbeddedFile> embedded_files()\n    {{\n        // Built on first use: the byte views are not constant expressions.\n        static const std::array<EmbeddedFile, {}> kFiles {{ {{\n", files.size());
        for (std::size_t i = 0; i < files.size(); ++i)
        {
            const std::string name = fs::relative(files[i], kAssetsDir).generic_string();
            const std::string data = std::format("kFile{}", i);
            text += std::format("            {{ \"{}\", {{ reinterpret_cast<const std::byte*>({}), sizeof({}) - 1 }} }},\n", json_escape(name), data, data);
        }
        text += "        } };\n        return kFiles;\n    }\n} // namespace rct3::assets\n";

        std::string previous;
        if (std::ifstream in(output); in)
            previous.assign(std::istreambuf_iterator<char>(in), { });
        if (previous != text || needs_rebuild(output, files))
            std::ofstream(output) << text;
        return output;
    }

    // The build's version (src/core/version.hpp): `git describe`, or "unknown" outside a git checkout (a source
    // tarball). Read on every run, so a new commit or tag shows without a clean build.
    std::string build_version()
    {
        std::string out;
        if (std::FILE* git = popen("git describe --tags --always --dirty", "r"))
        {
            for (std::int32_t c; (c = std::fgetc(git)) != EOF;)
                out += static_cast<char>(c);
            if (pclose(git) != 0)
                out.clear();
        }
        while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back())))
            out.pop_back();
        return out.empty() ? "unknown" : out;
    }

    // The source that defines rct3::core::version(); written again only when the version changes, so only it
    // recompiles.
    std::optional<fs::path> generate_version_source(const Config& cfg)
    {
        const fs::path output = cfg.out_dir() / "gen" / "version.cpp";
        if (!mkdir_p(output.parent_path()))
            return std::nullopt;
        const std::string text = std::format("// Generated by nob. Do not edit.\n#include \"core/version.hpp\"\n\nstd::string_view rct3::core::version()\n{{\n    return \"{}\";\n}}\n", json_escape(build_version()));
        std::string previous;
        if (std::ifstream in(output); in)
            previous.assign(std::istreambuf_iterator<char>(in), { });
        if (previous != text)
            std::ofstream(output) << text;
        return output;
    }

    // Whether `source` is another platform's file (see the top of this file).
    bool other_platforms_source(const fs::path& source)
    {
#if defined(_WIN32)
        constexpr std::array<std::string_view, 2> kOtherPlatforms = { "_ffmpeg", "_linux" };
#elif defined(__linux__)
        constexpr std::array<std::string_view, 1> kOtherPlatforms = { "_windows" };
#else
        constexpr std::array<std::string_view, 2> kOtherPlatforms = { "_windows", "_linux" };
#endif
        const std::string name = source.filename().string();
        const std::string_view stem = std::string_view(name).substr(0, name.find('.'));
        return std::ranges::any_of(kOtherPlatforms, [&](std::string_view other) { return stem.ends_with(other); });
    }

    // find_files without the other platforms' files. Every source list goes through it.
    std::vector<fs::path> find_sources(const fs::path& dir, std::string_view ext)
    {
        auto out = find_files(dir, ext);
        std::erase_if(out, other_platforms_source);
        return out;
    }

    std::vector<fs::path> core_sources(const Config& cfg)
    {
        std::vector<fs::path> out;
        for (auto& p : find_sources("src", ".cpp"))
        {
            if (!is_audio_source(p))
                out.push_back(std::move(p));
        }
        if (auto embedded = generate_embedded_assets(cfg))
            out.push_back(std::move(*embedded));
        if (auto version = generate_version_source(cfg))
            out.push_back(std::move(*version));
        return out;
    }

    bool uses_audio(const fs::path& source)
    {
        std::ifstream in(source);
        std::string line;
        while (std::getline(in, line))
        {
            if (line.starts_with("#include \"audio/") || line.starts_with("#include \"video/"))
                return true;
        }
        return false;
    }

    // Compiles src/audio/*.cpp and the miniaudio implementation unit (vendored code, warnings off).
    // The same build for C sources: the C compiler that goes with the C++ one, C17, no warnings (vendored code
    // only), plus `flags`.
    Config c_config(const Config& cfg, const std::vector<std::string>& flags)
    {
        Config c = cfg;
        if (const char* cc = std::getenv("CC"))
            c.cxx = cc;
        else if (const std::size_t plus = cfg.cxx.rfind("++"); plus != std::string::npos)
            c.cxx = cfg.cxx.substr(0, plus) + cfg.cxx.substr(plus + 2); // clang++-23 -> clang-23
        else
            c.cxx = "cc";
        c.compile_flags.clear();
        for (const auto& f : cfg.compile_flags)
        {
            if (f == "-std=c++26")
                c.compile_flags.push_back("-std=gnu17");
            else if (!f.starts_with("-W"))
                c.compile_flags.push_back(f);
        }
        c.compile_flags.push_back("-w");
        c.compile_flags.insert(c.compile_flags.end(), flags.begin(), flags.end());
        return c;
    }

    // Files the project does not track: too big for the repository, or under their own licence.
    // Each is pinned to a release and checked against its SHA-256 after download.
    struct Download
    {
        std::string_view url;
        std::string_view sha256;
        std::string_view file; ///< Under kDownloadDir
    };

    const fs::path kDownloadDir = "downloads";

    // Downloads `d` into kDownloadDir unless it is there (needs curl and sha256sum). A file that fails the check is
    // removed.
    bool fetch_one(const Download& d)
    {
        if (!mkdir_p(kDownloadDir))
            return false;
        const fs::path target = kDownloadDir / d.file;
        if (fs::exists(target))
        {
            log(Level::Info, "{} is already there", target.string());
            return true;
        }
        const fs::path partial = std::format("{}.part", target.string());
        Cmd get;
        get << "curl" << "-fL" << "--retry" << "2" << "-o" << partial.string() << std::string(d.url);
        if (!run(get))
            return false;
        const fs::path sums = kDownloadDir / "sha256.txt";
        {
            // Binary, so Windows does not end the line with a carriage return that sha256sum reads as part of the name.
            std::ofstream out(sums, std::ios::binary);
            out << d.sha256 << "  " << partial.generic_string() << "\n";
        }
        Cmd check;
        check << "sha256sum" << "--check" << "--quiet" << sums.string();
        const bool ok = run(check);
        std::error_code ec;
        fs::remove(sums, ec);
        if (!ok)
        {
            log(Level::Error, "{} does not match its checksum", d.url);
            fs::remove(partial, ec);
            return false;
        }
        fs::rename(partial, target, ec);
        return !ec;
    }

    bool compile_audio(const Config& cfg, std::vector<fs::path>& objects, std::vector<CompileEntry>& database, Procs& procs)
    {
        std::vector<fs::path> sources;
        for (auto& p : find_sources("src", ".cpp"))
        {
            if (is_audio_source(p))
                sources.push_back(std::move(p));
        }
        if (!compile(cfg, sources, objects, database, procs))
            return false;

        Config vendored = cfg;
        vendored.compile_flags.push_back("-w");
        if (!compile(vendored, { "third_party/miniaudio/miniaudio_impl.cpp" }, objects, database, procs))
            return false;
#ifdef _WIN32
        return true;
#else
        // The FFmpeg cut and our parts of it: the sources its sources.txt lists (the others are included by
        // them), with the defines FFmpeg's own build compiles them with.
        std::vector<fs::path> ffmpeg;
        std::ifstream list("third_party/ffmpeg/sources.txt");
        for (std::string line; std::getline(list, line);)
        {
            if (!line.empty())
                ffmpeg.push_back(fs::path("third_party/ffmpeg") / line);
        }
        if (ffmpeg.empty())
        {
            log(Level::Error, "third_party/ffmpeg/sources.txt is missing or empty");
            return false;
        }
        return compile(c_config(cfg, { "-Ithird_party/ffmpeg", "-DHAVE_AV_CONFIG_H", "-D_ISOC11_SOURCE", "-D_FILE_OFFSET_BITS=64", "-D_LARGEFILE_SOURCE", "-D_POSIX_C_SOURCE=200112", "-D_XOPEN_SOURCE=600" }), ffmpeg, objects, database, procs);
#endif
    }

    // Vendored code every target links: the stb_truetype and stb_image implementation units and the QuickJS-NG
    // script engine, built without our warnings.
    bool compile_vendored_core(const Config& cfg, std::vector<fs::path>& objects, std::vector<CompileEntry>& database, Procs& procs)
    {
        Config vendored = cfg;
        vendored.compile_flags.push_back("-w");
        if (!compile(vendored, { "third_party/stb/stb_truetype_impl.cpp", "third_party/stb/stb_image_impl.cpp" }, objects, database, procs))
            return false;
        return compile(c_config(cfg, { "-D_GNU_SOURCE" }), find_files("third_party/quickjs", ".c"), objects, database, procs);
    }

    Config with_audio_link(Config cfg)
    {
#ifdef _WIN32
        // No libdl on Windows; miniaudio loads its backends with LoadLibrary there. The WMA and WMV decoders
        // are Media Foundation's.
        cfg.link_flags.insert(cfg.link_flags.end(), { "-lpthread", "-lm", "-lmfplat", "-lmfuuid", "-lwmcodecdspuuid", "-lole32" });
#else
        cfg.link_flags.insert(cfg.link_flags.end(), { "-ldl", "-lpthread", "-lm" });
#endif
        return cfg;
    }

    // The app's flags: ImGui, Vulkan and OpenGL headers, app/ and the shaders slangc writes to build/<mode>/gen.
    // GLFW_INCLUDE_NONE (here and for ImGui) keeps glfw3.h from including the system's GL/gl.h, which the release
    // image does not have; the OpenGL renderer takes its declarations from the vendored glcorearb.h.
    Config app_config(const Config& cfg)
    {
        Config app = cfg;
        app.compile_flags.insert(app.compile_flags.end(), { "-Wno-missing-field-initializers", "-isystem", "third_party/imgui", "-isystem", "third_party/vulkan", "-isystem", "third_party/opengl", "-isystem", "third_party/glfw/include", "-DGLFW_INCLUDE_NONE", "-Iapp", std::format("-I{}", (cfg.out_dir() / "gen").string()) });
        return app;
    }

    // Library objects, tools (tools/<name>/main.cpp -> build/<mode>/<name>) and the single test binary.
    // Without `tools`, only the library and the tests are built (CI's sanitizer job runs nothing else).
    bool build_all(const Config& cfg, bool tools = true)
    {
        if (!mkdir_p(cfg.obj_dir()))
            return false;

        std::vector<CompileEntry> database;

        // Every compile goes into one pool, and the links wait for all of them, so no compiler slot stands idle
        // between the library, the tools and the tests.
        Procs procs(cfg.jobs);
        std::vector<fs::path> lib_objects;
        if (!compile(cfg, core_sources(cfg), lib_objects, database, procs))
            return false;
        if (!compile_vendored_core(cfg, lib_objects, database, procs))
            return false;

        std::vector<fs::path> audio_objects;
        if (!compile_audio(cfg, audio_objects, database, procs))
            return false;

        struct Binary
        {
            Config linker;
            fs::path output;
            std::vector<fs::path> objects; // Its own, without the library's
        };
        std::vector<Binary> binaries;
        for (const auto& main_cpp : tools ? find_sources("tools", ".cpp") : std::vector<fs::path> { })
        {
            const bool audio = uses_audio(main_cpp);
            Binary& tool = binaries.emplace_back(audio ? with_audio_link(cfg) : cfg, cfg.out_dir() / main_cpp.parent_path().filename());
            if (audio)
                tool.objects = audio_objects;
            if (!compile(cfg, { main_cpp }, tool.objects, database, procs))
                return false;
        }

        // All of tests/**/*.cpp (the doctest runner plus every *.test.cpp) links into one binary, together
        // with the audio module.
        Binary& test_binary = binaries.emplace_back(with_audio_link(cfg), cfg.test_binary(), audio_objects);
        Config tests = cfg;
        tests.compile_flags.push_back("-Wno-#warnings"); // doctest includes <ciso646>, which libstdc++ warns is gone in C++20
        // tests/precompiled.hpp, parsed once per mode (the sanitizer build makes its own). Without its timestamps
        // the file has the same bytes after every checkout, so a compiler cache still serves the tests that load it.
        const fs::path pch = cfg.obj_dir() / "tests_precompiled.pch";
        Config header = tests;
        header.compile_flags.insert(header.compile_flags.end(), { "-Xclang", "-fno-pch-timestamp", "-x", "c++-header" });
        const Cmd make_pch = compile_cmd(header, "tests/precompiled.hpp", pch);
        const bool pch_changed = !cfg.database_only && command_changed(pch, make_pch);
        if (const std::vector<fs::path> deps = depfile_inputs(pch); !cfg.database_only && (pch_changed || deps.empty() || needs_rebuild(pch, deps)))
        {
            if (!run(make_pch))
                return false;
        }
        Config precompiled = tests;
        precompiled.compile_flags.insert(precompiled.compile_flags.end(), { "-include-pch", pch.string() });
        for (const fs::path& source : find_sources("tests", ".cpp"))
        {
            // The runner defines doctest's implementation macro before its include, which a precompiled doctest
            // would come ahead of.
            if (source == "tests/test_main.cpp")
            {
                if (!compile(tests, { source }, test_binary.objects, database, procs))
                    return false;
                continue;
            }
            // compile_commands.json gets the test without the header, as an editor builds it alone.
            std::vector<CompileEntry> with_header;
            if (!compile(precompiled, { source }, test_binary.objects, with_header, procs))
                return false;
            database.push_back({ source, compile_cmd(tests, source, object_path(tests, source)).args });
        }
        if (!procs.wait_all())
            return false;
#ifdef _WIN32
        if (!utf8_code_page_object(cfg)) // made here, so the links below do not race to make it
            return false;
#endif

        // The links in parallel too, at most cfg.jobs at once (each linker runs threads of its own as well).
        std::counting_semaphore<> slots(static_cast<std::ptrdiff_t>(cfg.jobs));
        std::vector<std::future<bool>> links;
        for (Binary& binary : binaries)
        {
            binary.objects.insert(binary.objects.begin(), lib_objects.begin(), lib_objects.end());
            links.push_back(std::async(std::launch::async, [&binary, &slots] {
                slots.acquire();
                const bool linked = link(binary.linker, binary.output, binary.objects);
                slots.release();
                return linked;
            }));
        }
        bool linked = true;
        for (auto& l : links)
            linked = l.get() && linked;
        if (!linked)
            return false;

        // The app's sources too, as build_app compiles them, so editors find their headers.
        const Config app = app_config(cfg);
        for (const auto& source : find_sources("app", ".cpp"))
            database.push_back({ source, compile_cmd(app, source, object_path(app, source)).args });
        write_compile_commands(database);
        return true;
    }

    // slangc's GLSL is written for Vulkan; this turns it into OpenGL 4.5's, for the OpenGL backend
    // (app/render/opengl). The push constant block becomes uniform block 0 (its members are all vec4 and mat4,
    // laid out alike in std140). Each separate texture and sampler pair becomes one sampler2D at texture unit
    // = the Vulkan set, and the backend binds the draw's sampler object on every unit. Specialisation
    // constant K reads the macro SPECIALISATION_K, and the #version line is left for the backend to put back
    // in front of its defines. Line by line, as slangc writes each declaration on its own lines.
    std::string glsl_for_opengl(std::string_view vulkan)
    {
        std::string out;
        bool push_block = false;
        std::string specialisation;                  // The macro the next constant reads, after a layout(constant_id = K)
        std::size_t layout_line = std::string::npos; // Where the last line began when it was a lone layout(...)
        for (std::string_view line : vulkan | std::views::split('\n') | std::views::transform([](auto r) { return std::string_view(r); }))
        {
            if (line.starts_with("#version") || line.starts_with("#extension") || line.starts_with("#line"))
                continue;
            if (line == "layout(push_constant)")
            {
                push_block = true;
                continue;
            }
            if (line.starts_with("layout(constant_id = "))
            {
                specialisation = std::format("SPECIALISATION_{}", line.substr(21, line.find(')') - 21));
                continue;
            }
            std::string text { line };
            if (push_block && text.starts_with("layout(std430) uniform"))
            {
                text.replace(0, 14, "layout(std140, binding = 0)");
                push_block = false;
            }
            if (const std::string_view set = "layout(binding = 0, set = "; text.starts_with(set))
                text = std::format("layout(binding = {}", text.substr(set.size()));
            if (text.starts_with("uniform sampler "))
            {
                out.resize(std::min(layout_line, out.size())); // Its layout line goes with it
                continue;
            }
            layout_line = text.starts_with("layout(") && text.ends_with(")") ? out.size() : std::string::npos;
            if (!specialisation.empty() && text.starts_with("const ") && text.contains(" = "))
            {
                text = std::format("{} = {};", text.substr(0, text.find(" = ")), specialisation);
                specialisation.clear();
            }
            for (std::size_t at = 0; (at = text.find("sampler2D(", at)) != std::string::npos;)
            {
                // sampler2D(TEXTURE,SAMPLER) -> TEXTURE
                const std::size_t comma = text.find(',', at);
                const std::size_t close = text.find(')', at);
                text.replace(at, close + 1 - at, text.substr(at + 10, comma - at - 10));
            }
            for (const auto [from, to] : { std::pair { "uniform texture2D", "uniform sampler2D" }, std::pair { "gl_VertexIndex", "gl_VertexID" }, std::pair { "gl_BaseVertex", "0" } })
            {
                for (std::size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += std::strlen(to))
                    text.replace(at, std::strlen(from), to);
            }
            out += text;
            out += '\n';
        }
        return out;
    }

    // The graphical viewer in app/. Not part of `build` so the library and tests never need Vulkan or the windowing
    // headers.
    // Shaders (app/shaders/NAME.slang, entry points vertex_main and fragment_main) are compiled with slangc into
    // NAME.vert.inc and NAME.frag.inc, C arrays of SPIR-V words included by the sources, and NAME.vert.glsl.inc
    // and NAME.frag.glsl.inc, OpenGL GLSL as string literals (glsl_for_opengl). Files without an entry point are
    // modules the others import.
    bool build_app(const Config& cfg, fs::path& binary)
    {
        if (!mkdir_p(cfg.obj_dir()))
            return false;
        const fs::path gen_dir = cfg.out_dir() / "gen";
        if (!mkdir_p(gen_dir))
            return false;

        // Stages compile on their own: a program may share another's vertex stage. Any shader file changing
        // rebuilds them all, as a module may have changed.
        const std::vector<fs::path> shaders = find_files("app/shaders", ".slang");
        for (const auto& source : shaders)
        {
            std::ifstream in(source);
            const std::string text { std::istreambuf_iterator<char>(in), { } };
            for (const auto [stage, ext] : { std::pair { "vertex", "vert" }, std::pair { "fragment", "frag" } })
            {
                if (text.find(std::format("[shader(\"{}\")]", stage)) == std::string::npos)
                    continue;
                const fs::path output = gen_dir / std::format("{}.{}.inc", source.stem().string(), ext);
                const fs::path gl_output = gen_dir / std::format("{}.{}.glsl.inc", source.stem().string(), ext);
                if (!needs_rebuild(output, shaders) && !needs_rebuild(gl_output, shaders))
                    continue;
                const fs::path spirv = gen_dir / std::format("{}.{}.spv", source.stem().string(), ext);
                Cmd cmd;
                cmd << "slangc" << source.string() << "-I" << "app/shaders" << "-entry" << std::format("{}_main", stage) << "-stage" << stage << "-target" << "spirv" << "-profile" << "spirv_1_6" << "-O2" << "-o" << spirv.string();
                if (!run(cmd))
                    return false;
                std::ifstream code(spirv, std::ios::binary);
                const std::string bytes { std::istreambuf_iterator<char>(code), { } };
                std::string words = "{";
                for (std::size_t i = 0; i + 4 <= bytes.size(); i += 4)
                {
                    std::uint32_t word = 0;
                    std::memcpy(&word, bytes.data() + i, 4);
                    words += std::format("{}0x{:08x}", i == 0 ? "" : ",", word);
                }
                std::ofstream(output) << words << "}\n";

                const fs::path glsl = gen_dir / std::format("{}.{}.glsl", source.stem().string(), ext);
                Cmd gl;
                gl << "slangc" << source.string() << "-I" << "app/shaders" << "-entry" << std::format("{}_main", stage) << "-stage" << stage << "-target" << "glsl" << "-profile" << "glsl_450" << "-O2" << "-o" << glsl.string();
                if (!run(gl))
                    return false;
                std::ifstream text_in(glsl);
                const std::string text { std::istreambuf_iterator<char>(text_in), { } };
                std::ofstream(gl_output) << "R\"glsl(" << glsl_for_opengl(text) << ")glsl\"\n";
            }
        }

        std::vector<CompileEntry> ignored;
        Procs procs(cfg.jobs);

        // Dear ImGui is vendored as-is; its warnings are not ours.
        Config third_party = cfg;
        third_party.compile_flags.insert(third_party.compile_flags.end(), { "-w", "-isystem", "third_party/imgui", "-isystem", "third_party/vulkan", "-isystem", "third_party/glfw/include", "-DGLFW_INCLUDE_NONE" });
        std::vector<fs::path> imgui_sources = find_files("third_party/imgui", ".cpp");
        std::vector<fs::path> objects;
        if (!compile(third_party, imgui_sources, objects, ignored, procs))
            return false;

        // GLFW, vendored and built in, so neither building nor running needs a GLFW library. On Linux it has both
        // the X11 and the Wayland back end, and opens their libraries at run time.
        std::vector<fs::path> glfw_sources = find_files("third_party/glfw/src", ".c");
#ifdef _WIN32
        const std::vector<std::string_view> other_platforms = { "posix_", "linux_", "x11_", "xkb_", "glx_", "wl_" };
#else
        const std::vector<std::string_view> other_platforms = { "win32_", "wgl_" };
#endif
        std::erase_if(glfw_sources, [&](const fs::path& p) { return std::ranges::any_of(other_platforms, [&](std::string_view prefix) { return p.filename().string().starts_with(prefix); }); });
#ifdef _WIN32
        const Config glfw = c_config(cfg, { "-D_GLFW_WIN32", "-DUNICODE", "-D_UNICODE" });
#else
        const Config glfw = c_config(cfg, { "-D_GLFW_X11", "-D_GLFW_WAYLAND", "-D_DEFAULT_SOURCE", "-DHAVE_MEMFD_CREATE" });
#endif
        if (!compile(glfw, glfw_sources, objects, ignored, procs))
            return false;

        const Config app = app_config(cfg);
        std::vector<fs::path> lib_sources = core_sources(cfg);
        // The library as the tests build it: the same command for the same object, or each build would redo the other's.
        if (!compile(cfg, lib_sources, objects, ignored, procs))
            return false;
        if (!compile_vendored_core(cfg, objects, ignored, procs))
            return false;
        if (!compile_audio(cfg, objects, ignored, procs))
            return false;
        if (!compile(app, find_sources("app", ".cpp"), objects, ignored, procs) || !procs.wait_all())
            return false;

        binary = cfg.out_dir() / "rct3pp";
        Config linker = with_audio_link(cfg);
#ifdef _WIN32
        // The Vulkan loader is the system's (it must match the driver), so its import library is searched as one
        // even in a -static link.
        linker.link_flags.insert(linker.link_flags.end(), { "-Wl,-Bdynamic", "-lvulkan-1", "-Wl,-Bstatic", "-lgdi32" });
#else
        linker.link_flags.push_back("-lvulkan");
#endif
        return link(linker, binary, objects);
    }

    // Fuzz targets: fuzz/<name>.cpp -> build/fuzz/<name>, linked with the library objects.
    bool build_fuzz(const Config& cfg, std::vector<fs::path>& targets)
    {
        if (!mkdir_p(cfg.obj_dir()))
            return false;

        std::vector<CompileEntry> database;
        Procs procs(cfg.jobs);

        std::vector<fs::path> lib_objects;
        if (!compile(cfg, core_sources(cfg), lib_objects, database, procs))
            return false;
        if (!compile_vendored_core(cfg, lib_objects, database, procs))
            return false;

        std::vector<fs::path> audio_objects;
        for (const auto& source : find_sources("fuzz", ".cpp"))
        {
            const bool audio = uses_audio(source);
            if (audio && audio_objects.empty() && !compile_audio(cfg, audio_objects, database, procs))
                return false;
            std::vector<fs::path> objects = lib_objects;
            if (audio)
                objects.insert(objects.end(), audio_objects.begin(), audio_objects.end());
            if (!compile(cfg, { source }, objects, database, procs) || !procs.wait_all())
                return false;
            const fs::path binary = cfg.out_dir() / source.stem();
            if (!link(audio ? with_audio_link(cfg) : cfg, binary, objects))
                return false;
            targets.push_back(binary);
        }
        return true;
    }

    // Formats our own sources with clang-format using the style in .clang-format, and the scripts with Prettier.
    // With `check` it only reports files that would change. Vendored code in third_party/ is never touched.
    // CLANGFORMAT overrides the clang-format binary.
    bool run_format(bool check)
    {
        std::vector<fs::path> files;
        for (const char* dir : { "src", "tests", "tools", "fuzz", "app" })
        {
            if (!fs::exists(dir))
                continue;
            for (const char* ext : { ".cpp", ".hpp", ".h" })
            {
                const auto found = find_files(dir, ext);
                files.insert(files.end(), found.begin(), found.end());
            }
        }
        files.push_back("nob.cpp");
        files.push_back("nob.hpp");
        const char* binary = std::getenv("CLANGFORMAT");
        Cmd cmd;
        cmd << (binary ? binary : "clang-format") << "--style=file";
        if (check)
            cmd << "--dry-run" << "-Werror";
        else
            cmd << "-i";
        for (const auto& f : files)
            cmd << f.string();
        bool ok = run(cmd);

        // Bare int, unsigned, short and long, whose width depends on the compiler, and the long names the short ones
        // in src/core/types.hpp stand for: std::int32_t and the rest, std::size_t, float and double (AGENTS.md,
        // "Number types"; nob itself does not use that header, so only the first rule holds here). Comments,
        // literals and preprocessor lines are skipped. Allowed: a line marked `// c-api`, `int main(int argc`, and
        // `unsigned char` handed to a <cctype> function on the same line.
        if (check)
        {
            const auto word_char = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; };
            constexpr std::array<std::string_view, 11> kCctype { "std::isalnum(", "std::isalpha(", "std::isdigit(", "std::isspace(", "std::isupper(", "std::islower(", "std::isxdigit(", "std::ispunct(", "std::isprint(", "std::tolower(", "std::toupper(" };
            constexpr std::array<std::string_view, 11> kLong { "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t", "size_t", "float", "double" };
            constexpr std::array<std::string_view, 11> kShort { "i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "usize", "f32", "f64" };
            for (const auto& f : files)
            {
                const bool short_names = f != "nob.cpp" && f != "nob.hpp" && f != fs::path("src/core/types.hpp");
                std::ifstream in(f, std::ios::binary);
                const std::string text { std::istreambuf_iterator<char>(in), { } };

                // 1. Blank out comments and literals, keeping the newlines so lines still line up.
                std::string code = text;
                std::size_t i = 0;
                const auto blank_to = [&](std::size_t end) {
                    for (end = std::min(end, text.size()); i < end; ++i)
                        if (code[i] != '\n')
                            code[i] = ' ';
                };
                while (i < text.size())
                {
                    const char c = text[i];
                    if (text.compare(i, 2, "//") == 0)
                        blank_to(text.find('\n', i));
                    else if (text.compare(i, 2, "/*") == 0)
                    {
                        const std::size_t end = text.find("*/", i + 2);
                        blank_to(end == std::string::npos ? end : end + 2);
                    }
                    else if (text.compare(i, 2, "R\"") == 0)
                    {
                        const std::size_t open = text.find('(', i);
                        const std::string close = std::format("){}\"", text.substr(i + 2, open - i - 2));
                        const std::size_t end = text.find(close, open);
                        blank_to(end == std::string::npos ? end : end + close.size());
                    }
                    else if (c == '"' || c == '\'')
                    {
                        std::size_t end = i + 1;
                        while (end < text.size() && text[end] != c && text[end] != '\n')
                            end += text[end] == '\\' ? 2 : 1;
                        blank_to(end + 1);
                    }
                    else if (std::isdigit(static_cast<unsigned char>(c)) != 0) // A number, with its digit separators
                        while (i < text.size() && (word_char(text[i]) || text[i] == '\'' || text[i] == '.'))
                            ++i;
                    else if (word_char(c))
                        while (i < text.size() && word_char(text[i]))
                            ++i;
                    else
                        ++i;
                }

                // 2. Look for the words line by line.
                std::size_t number = 0;
                for (std::size_t start = 0; start < code.size(); ++number)
                {
                    const std::size_t end = std::min(code.find('\n', start), code.size());
                    const std::string_view line = std::string_view(code).substr(start, end - start);
                    const std::string_view original = std::string_view(text).substr(start, end - start);
                    start = end + 1;
                    if (original.contains("c-api") || line.contains("int main(int argc") || line.find_first_not_of(" \t") == std::string_view::npos || line[line.find_first_not_of(" \t")] == '#')
                        continue;
                    const bool cctype = std::ranges::any_of(kCctype, [&](std::string_view name) { return line.contains(name); });
                    std::vector<std::string_view> words;
                    for (std::size_t w = 0; w < line.size();)
                    {
                        if (!word_char(line[w]))
                        {
                            ++w;
                            continue;
                        }
                        const std::size_t from = w;
                        while (w < line.size() && word_char(line[w]))
                            ++w;
                        words.push_back(line.substr(from, w - from));
                    }
                    for (std::size_t w = 0; w < words.size(); ++w)
                    {
                        const bool bare = words[w] == "int" || words[w] == "unsigned" || words[w] == "short" || words[w] == "long";
                        if (bare && !(cctype && words[w] == "unsigned" && w + 1 < words.size() && words[w + 1] == "char"))
                        {
                            log(Level::Error, "{}:{}: bare `{}`: use a short number type from core/types.hpp, or mark a C API line `// c-api` (AGENTS.md, \"Number types\")", f.string(), number + 1, words[w]);
                            ok = false;
                            break;
                        }
                        const auto at = std::ranges::find(kLong, words[w]);
                        const std::size_t from = static_cast<std::size_t>(words[w].data() - line.data());
                        const bool std_name = at < kLong.end() - 2 ? from >= 5 && line.substr(from - 5, 5) == "std::" : at != kLong.end();
                        if (short_names && std_name)
                        {
                            log(Level::Error, "{}:{}: `{}`: use `{}` from core/types.hpp, or mark a C API line `// c-api` (AGENTS.md, \"Number types\")", f.string(), number + 1, words[w], kShort[static_cast<std::size_t>(at - kLong.begin())]);
                            ok = false;
                            break;
                        }
                    }
                }
            }
        }

        // The scripts and their prelude go through Prettier (.prettierrc.json), fetched by npx at the pinned
        // version: formatting differs between releases. Without npx they are skipped, as tsc is optional too.
        Cmd probe;
        probe << "npx" << "--version";
        if (!run(probe))
        {
            log(Level::Warn, "scripts not formatted: Prettier needs npx on PATH (Node.js)");
            return ok;
        }
        Cmd prettier;
        prettier << "npx" << "--yes" << "prettier@3.9.10" << (check ? "--check" : "--write") << "scripts" << "assets/scripting";
        return run(prettier) && ok;
    }

    // Runs clang-tidy over `files`, or over all our library, tool, fuzz and app sources when none are given, using the
    // compile database written by the build. The checks come from .clang-tidy. The files are split across the
    // available cores. CLANGTIDY overrides the binary.
    bool run_tidy(std::size_t jobs, std::vector<fs::path> files)
    {
        if (files.empty())
        {
            for (const char* dir : { "src", "tools", "fuzz", "app" })
            {
                const auto found = find_sources(dir, ".cpp");
                files.insert(files.end(), found.begin(), found.end());
            }
        }
        // A file named on the command line may be another platform's (CI passes what a pull request changed); it
        // is not in the compile database, so clang-tidy could not read it.
        std::erase_if(files, other_platforms_source);
        if (!fs::exists(kBuildDir / "compile_commands.json"))
        {
            log(Level::Error, "no {}: run ./nob build first", (kBuildDir / "compile_commands.json").string());
            return false;
        }
        const char* binary = std::getenv("CLANGTIDY");
        const std::size_t chunk = std::max<std::size_t>(1, (files.size() + jobs - 1) / jobs);
        std::vector<std::future<bool>> pending;
        for (std::size_t begin = 0; begin < files.size(); begin += chunk)
        {
            const std::size_t end = std::min(files.size(), begin + chunk);
            pending.push_back(std::async(std::launch::async, [&files, binary, begin, end] {
                Cmd cmd;
                cmd << (binary ? binary : "clang-tidy") << "-p" << kBuildDir.string() << "--quiet";
                for (std::size_t i = begin; i < end; ++i)
                    cmd << files[i].string();
                return run(cmd);
            }));
        }
        bool ok = true;
        for (auto& f : pending)
            ok = f.get() && ok;
        return ok;
    }

    constexpr std::array kDownloads = {
        // GNU Unifont, the fallback for characters the game fonts lack. SIL OFL 1.1, or GPL-2.0-or-later with
        // the font embedding exception.
        Download { "https://unifoundry.com/pub/unifont/unifont-15.0.06/font-builds/unifont-15.0.06.ttf", "9282b6eff54eeca2e7f58c9a40a91049bd219f3e6a45fbee8eba013379b9af3a", "unifont-15.0.06.ttf" },
    };

    // The packages players download, in build/dist: rct3pp-VERSION-PLATFORM holds the viewer, README, LICENSE,
    // CHANGELOG, the icons and the sample layout files (docs/layouts) (the viewer is one file: GLFW and the C++ runtime are built in, and the Vulkan
    // loader, which must match the graphics driver, is the system's); rct3pp-tools-VERSION-PLATFORM the command
    // line tools and LICENSE. Linux gets .tar.gz, Windows .zip.
    bool run_package(const Config& cfg)
    {
        fs::path viewer;
        if (!build_all(cfg) || !build_app(cfg, viewer))
            return false;
#ifdef _WIN32
        // shortcut: x86-64 only; upgrade when another architecture is built.
        constexpr std::string_view kPlatform = "windows-x86_64";
#else
        constexpr std::string_view kPlatform = "linux-x86_64";
#endif
        const std::string version = build_version();
        const fs::path packages = kBuildDir / "package";
        const fs::path dist = kBuildDir / "dist";
        std::error_code ec;
        fs::remove_all(packages, ec);
        fs::remove_all(dist, ec);
        if (!mkdir_p(dist))
            return false;

        const fs::path game = packages / std::format("rct3pp-{}-{}", version, kPlatform);
        const fs::path tools = packages / std::format("rct3pp-tools-{}-{}", version, kPlatform);
        fs::create_directories(game / "icons");
        fs::create_directories(tools);
        try
        {
            const fs::path binary = std::format("{}{}", viewer.string(), kExe);
            fs::copy_file(binary, game / binary.filename());
            for (const char* doc : { "README.md", "LICENSE", "CHANGELOG.md" })
                fs::copy_file(doc, game / doc);
            fs::copy("assets/icon", game / "icons");
            fs::copy("docs/layouts", game / "layouts");
            // Every binary has the built-in font (assets/fonts), whose licence must go with it.
            fs::copy_file("assets/fonts/OFL.txt", game / "NotoSans-OFL.txt");
            for (const auto& main_cpp : find_sources("tools", ".cpp"))
            {
                const std::string name = std::format("{}{}", main_cpp.parent_path().filename().string(), kExe);
                fs::copy_file(cfg.out_dir() / name, tools / name);
            }
            fs::copy_file("LICENSE", tools / "LICENSE");
            fs::copy_file("assets/fonts/OFL.txt", tools / "NotoSans-OFL.txt");
        }
        catch (const fs::filesystem_error& e)
        {
            log(Level::Error, "{}", e.what());
            return false;
        }

        for (const fs::path& folder : { game, tools })
        {
            Cmd pack;
#ifdef _WIN32
            pack << "zip" << "-qr" << fs::absolute(dist / std::format("{}.zip", folder.filename().string())).string() << folder.filename().string();
            // zip stores paths as given, so it runs from the packages' folder.
            const fs::path here = fs::current_path();
            fs::current_path(packages);
            const bool packed = run(pack);
            fs::current_path(here);
#else
            pack << "tar" << "-czf" << (dist / std::format("{}.tar.gz", folder.filename().string())).string() << "-C" << packages.string() << folder.filename().string();
            const bool packed = run(pack);
#endif
            if (!packed)
                return false;
        }
        log(Level::Info, "packages in {}", dist.string());
        return true;
    }

    // Downloads what is missing (needs curl and sha256sum). A file that fails the check is removed.
    bool run_fetch()
    {
        for (const Download& d : kDownloads)
        {
            if (!fetch_one(d))
                return false;
        }
        return true;
    }

    // Runs one fuzz target for `seconds`. New inputs land in the git-ignored local/ directory, crashes too.
    bool run_fuzz(const fs::path& binary, std::int32_t seconds)
    {
        const std::string name = binary.filename().string();
        const fs::path corpus = fs::path("local") / "fuzz-corpus" / name;
        const fs::path crashes = fs::path("local") / "fuzz-crashes" / name;
        if (!mkdir_p(corpus) || !mkdir_p(crashes))
            return false;

        Cmd cmd;
        // -timeout: libFuzzer's default of 1200 s per input outlasts the CI job, so a hang was a cancelled job with
        // no input kept; 10 s is far above any sane input and reports a hang as a saved timeout input instead.
        cmd << binary.string() << std::format("-max_total_time={}", seconds) << "-timeout=10" << std::format("-artifact_prefix={}/", crashes.string()) << "-print_final_stats=1";
        if (fs::exists("fuzz/ovl.dict"))
            cmd << "-dict=fuzz/ovl.dict";
        cmd << corpus.string();
        const fs::path seeds = fs::path("fuzz") / "seeds" / name;
        if (fs::exists(seeds))
            cmd << seeds.string();
        return run(cmd);
    }

} // namespace

int main(int argc, char** argv)
{
    go_rebuild_urself(argv, __FILE__, std::array<fs::path, 1> { "nob.hpp" });

    std::string command = "build";
    bool release = false;
    bool sanitize = false;
    bool check = false;
    bool tools = true;
    std::vector<std::string> test_args;
    std::string fuzz_target;
    std::string script;               ///< For ./nob script
    std::vector<fs::path> tidy_files; ///< For ./nob tidy; empty for all
    std::int32_t fuzz_seconds = 30;
    std::int32_t jobs = 0;

    for (std::int32_t i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--release")
            release = true;
        else if (arg == "--sanitize")
            sanitize = true;
        else if (arg == "--no-tools")
            tools = false;
        else if (arg == "--seconds" && i + 1 < argc)
            fuzz_seconds = std::atoi(argv[++i]);
        else if ((arg == "-j" || arg == "--jobs") && i + 1 < argc)
            jobs = std::atoi(argv[++i]);
        else if (arg.starts_with("-j") && arg.size() > 2)
            jobs = std::atoi(argv[i] + 2);
        else if (arg == "--filter" && i + 1 < argc)
            test_args.push_back(std::format("-tc=*{}*", argv[++i]));
        else if (arg == "--")
        {
            for (++i; i < argc; ++i)
                test_args.emplace_back(argv[i]);
        }
        else if (arg == "build" || arg == "test" || arg == "clean" || arg == "fuzz" || arg == "app" || arg == "run" || arg == "format" || arg == "tidy" || arg == "fetch" || arg == "script" || arg == "package")
            command = arg;
        else if (command == "script" && !arg.starts_with("-"))
            script = arg;
        else if (command == "tidy" && !arg.starts_with("-"))
            tidy_files.emplace_back(arg);
        else if (arg == "--check")
            check = true;
        else if (command == "fuzz" && !arg.starts_with("-"))
            fuzz_target = arg;
        else
        {
            log(Level::Error,
                "unknown argument '{}'. usage: ./nob [build|test|clean|app] [--release] [--sanitize] [--no-tools] [-j N] "
                "[--filter TEXT] [-- TEST_ARGS...] | ./nob fuzz [TARGET] [--seconds N] | ./nob format [--check] | ./nob tidy [FILE...] | ./nob fetch | ./nob package | ./nob script [FILE] [-- APP_ARGS...]",
                arg);
            return 2;
        }
    }

    if (command == "clean")
    {
        std::error_code ec;
        fs::remove_all(kBuildDir, ec);
        return ec ? 1 : 0;
    }

    if (command == "format")
        return run_format(check) ? 0 : 1;

    if (command == "fetch")
        return run_fetch() ? 0 : 1;

    if (command == "fuzz")
    {
        if (fuzz_seconds <= 0) // libFuzzer would read -max_total_time=0 as no limit
        {
            log(Level::Error, "--seconds must be at least 1");
            return 1;
        }
        const Config cfg = make_config(false, false, true, job_count(jobs));
        std::vector<fs::path> targets;
        if (!build_fuzz(cfg, targets))
            return 1;
        // Every target runs even after one crashes, so a single run (as in CI) finds the crashes of all of them.
        bool ok = true;
        for (const auto& t : targets)
        {
            if (!fuzz_target.empty() && t.filename() != fuzz_target)
                continue;
            ok = run_fuzz(t, fuzz_seconds) && ok;
        }
        return ok ? 0 : 1;
    }

    if (command == "package")
        return run_package(make_config(true, false, false, job_count(jobs))) ? 0 : 1;

    Config cfg = make_config(release, sanitize, false, job_count(jobs));
    cfg.database_only = command == "tidy"; // clang-tidy reads the sources itself; it needs only their flags

    if (command == "app" || command == "run" || command == "script")
    {
        fs::path binary;
        if (!build_app(cfg, binary))
            return 1;
        if (command == "app")
            return 0;
        Cmd run_cmd;
        run_cmd << binary.string();
        if (command == "script")
        {
            // Every script under scripts/tests when none is named.
            const std::vector<fs::path> scripts = script.empty() ? find_files("scripts/tests", ".ts") : std::vector<fs::path> { script };
            if (std::ranges::any_of(scripts, [](const fs::path& p) { return p.extension() == ".ts"; }))
            {
                Cmd probe;
                probe << "tsc" << "--version";
                if (!run(probe))
                {
                    log(Level::Error, "TypeScript scripts need tsc on PATH (npm install -g typescript); .js scripts run without it");
                    return 1;
                }
                // TypeScript compiles to build/scripts with the same path under scripts/ (scripts/tsconfig.json).
                Cmd tsc;
                tsc << "tsc" << "-p" << "scripts";
                if (!run(tsc))
                    return 1;
            }
            // Each script's log and screenshots go to build/scripts/report/NAME for review. Each also gets a data
            // folder of its own, build/scripts/data/NAME, made fresh, so no script sees what another saved; it
            // starts as a copy of RCT3PP_DATA when that is set.
            const char* data_env = std::getenv("RCT3PP_DATA");
            const fs::path data_template = data_env ? fs::path(data_env) : fs::path();
            // A park to start custom scenarios from, for folders whose new_scenarios/ is empty: the install's
            // first campaign park, found without regard to case as the game's files are.
            fs::path start_park;
            if (const char* game = std::getenv("RCT3PP_GAME_PATH"); game && fs::is_directory(game))
                for (const fs::directory_entry& entry : fs::recursive_directory_iterator(game, fs::directory_options::skip_permission_denied))
                {
                    std::string name = entry.path().filename().string();
                    std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
                    if (name == "vanillahills.dat")
                    {
                        start_park = entry.path();
                        break;
                    }
                }
            std::vector<std::string> failed;
            for (const fs::path& file : scripts)
            {
                const fs::path js = file.extension() == ".ts" ? kBuildDir / "scripts" / fs::relative(file, "scripts").replace_extension(".js") : file;
                const fs::path folder = kBuildDir / "scripts" / "report" / file.stem();
                std::error_code ec;
                fs::remove_all(folder, ec);
                const fs::path data = kBuildDir / "scripts" / "data" / file.stem();
                fs::remove_all(data, ec);
                fs::create_directories(data);
                if (!data_template.empty() && fs::is_directory(data_template))
                    fs::copy(data_template, data, fs::copy_options::recursive);
                if (!start_park.empty() && (!fs::is_directory(data / "new_scenarios") || fs::is_empty(data / "new_scenarios")))
                {
                    fs::create_directories(data / "new_scenarios");
                    fs::copy_file(start_park, data / "new_scenarios" / start_park.filename());
                }
#ifdef _WIN32
                _putenv_s("RCT3PP_DATA", fs::absolute(data).string().c_str());
#else
                setenv("RCT3PP_DATA", fs::absolute(data).c_str(), 1);
#endif
                Cmd one;
                // Headless: no window pops up, the frames still draw for the screenshots, and no vsync stops them
                // while the screen sleeps. Uncapped, so the script runs as fast as the machine draws.
                one << binary.string() << "--script" << js.string() << "--script-report" << folder.string() << "--headless" << "--max-fps" << "0" << "--seed" << "1";
                one.append(test_args);
                const bool passed = run(one);
                log(passed ? Level::Info : Level::Error, "{}: {}, report in {}", file.stem().string(), passed ? "passed" : "failed", folder.string());
                if (!passed)
                    failed.push_back(file.stem().string());
            }
            log(failed.empty() ? Level::Info : Level::Error, "{} of {} scripts passed", scripts.size() - failed.size(), scripts.size());
            return failed.empty() ? 0 : 1;
        }
        run_cmd.append(test_args);
        return run(run_cmd) ? 0 : 1;
    }

    if (!build_all(cfg, tools))
        return 1;
    if (command == "tidy")
    {
        // The app's renderers include the shaders build_app compiles (with slangc); with database_only it compiles
        // nothing else.
        fs::path unused;
        const bool app = tidy_files.empty() || std::ranges::any_of(tidy_files, [](const fs::path& f) { return *f.begin() == "app"; });
        if (app && !build_app(cfg, unused))
            return 1;
        return run_tidy(job_count(jobs), tidy_files) ? 0 : 1;
    }
    if (command != "test")
        return 0;

    Cmd cmd;
    cmd << cfg.test_binary().string();
    cmd.append(test_args);
    return run(cmd) ? 0 : 1;
}
