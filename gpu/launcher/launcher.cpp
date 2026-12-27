// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include "launcher/launcher.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "launcher/converter.h"
#include "launcher/start_window.h"
#include "options/lm_options.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#ifndef LM_VERSION
#define LM_VERSION "dev"
#endif

namespace {
namespace fs = std::filesystem;
enum Exit { Good = 0, GameError = 1, NoGame = 2, OtherGame = 3, Cancelled = 4, ConversionFailed = 5, Usage = 64 };

struct Arguments {
    fs::path game, data;
    bool prepare = false, window = true, console = false;
    int fullscreen = -1;
};

std::string Text(const fs::path& path) {
#ifdef _WIN32
    const auto text = path.generic_u8string(); // with "/": the runtime splits paths there
    return {text.begin(), text.end()};
#else
    return path.string();
#endif
}
fs::path PathOf(const char* text) {
    return fs::path(reinterpret_cast<const char8_t*>(text));
}

fs::path Self() {
#ifdef _WIN32
    std::vector<wchar_t> name(32768);
    return fs::path(std::wstring(name.data(), GetModuleFileNameW(nullptr, name.data(), DWORD(name.size()))));
#else
    return fs::read_symlink("/proc/self/exe");
#endif
}

fs::path DefaultData() {
#ifdef _WIN32
    if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA")) {
        return fs::path(local) / "LuminesRecomp";
    }
#else
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && data[0] == '/') {
        return fs::path(data) / "LuminesRecomp";
    }
    if (const char* home = std::getenv("HOME")) {
        return fs::path(home) / ".local/share/LuminesRecomp";
    }
#endif
    return fs::current_path() / "LuminesRecomp";
}

void SetEnvironment(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

int Help(const char* program) {
    std::printf("Lumines Remastered Recompiled " LM_VERSION "\n\n"
                "%s [options]\n"
                "  --game=FOLDER   the extracted dump (it holds eboot.bin and sce_sys)\n"
                "  --data=FOLDER   saves, settings and the converted game (now: %s)\n"
                "  --prepare       only convert the game, without a window\n"
                "  --no-launcher   straight into the game\n"
                "  --fullscreen, --windowed\n"
                "  --console       the game's log on the console instead of in logs/lumines.log\n"
                "  --version\n",
                program, Text(DefaultData()).c_str());
    return Good;
}

/// -1: go on.
int Parse(int argc, char** argv, Arguments& out) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto value = [&](const char* name) -> const char* {
            const std::size_t length = std::strlen(name);
            if (arg.compare(0, length, name) != 0) return nullptr;
            if (arg.size() == length) return i + 1 < argc ? argv[++i] : "";
            return arg[length] == '=' ? argv[i] + length + 1 : nullptr;
        };
        if (const char* game = value("--game")) {
            out.game = PathOf(game);
        } else if (const char* data = value("--data")) {
            out.data = PathOf(data);
        } else if (arg == "--prepare") {
            out.prepare = true;
        } else if (arg == "--no-launcher") {
            out.window = false;
        } else if (arg == "--fullscreen") {
            out.fullscreen = 1;
        } else if (arg == "--windowed") {
            out.fullscreen = 0;
        } else if (arg == "--console") {
            out.console = true;
        } else if (arg == "--version") {
            std::puts(LM_VERSION);
            return Good;
        } else if (arg == "--help" || arg == "-h") {
            return Help(argv[0]);
        } else if (!arg.empty() && arg[0] != '-' && out.game.empty()) {
            out.game = PathOf(argv[i]); // a folder dropped on the program
        } else {
            std::fprintf(stderr, "Unknown option: %s (see --help)\n", argv[i]);
            return Usage;
        }
    }
    return -1;
}

/// The game folder of the last time.
fs::path Remembered(const fs::path& data) {
    std::ifstream file(data / "game.txt", std::ios::binary);
    std::string line;
    std::getline(file, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    return PathOf(line.c_str());
}

#ifndef _WIN32
volatile std::sig_atomic_t child_id = 0;
void PassOn(int signal) {
    if (child_id) kill(pid_t(child_id), signal);
}
#endif

/// The last thing the log says, for the message after a crash.
std::string LastWords(const fs::path& log) {
    std::ifstream file(log, std::ios::binary);
    std::string line, last;
    while (std::getline(file, line)) {
        for (const char* mark : {"FATAL", "ERROR", "STOP:", "failed:"}) {
            if (line.find(mark) != std::string::npos) last = line.substr(0, 300);
        }
    }
    return last;
}

int Play(const Converter::Game& game, const fs::path& data, const fs::path& converted, bool console, bool window) {
    const fs::path logs = data / "logs", log = logs / "lumines.log";
    std::error_code ignored;
    fs::create_directories(logs, ignored);
    fs::remove(logs / "lumines.old.log", ignored);
    fs::rename(log, logs / "lumines.old.log", ignored);

    SetEnvironment("LM_GAME", "1");
    SetEnvironment("BB_GPU_USER_DIR", Text(data));
    for (const auto& [name, value] : {std::pair{"BB_SKIP_GAME_CHECK", "1"}, std::pair{"BB_COPY_GPU_BUFFERS", "1"},
                                      std::pair{"BB_GPU_WRITE_TWINS", "1"}, std::pair{"BB_GPU_WRITE_TWINS_MAX", "65536"},
                                      std::pair{"BB_VBLANK_HZ", "60"}}) {
        if (!std::getenv(name)) SetEnvironment(name, value);
    }
#ifdef _WIN32
    // Wine on an AMD card: Linux' driver refuses work on memory shared with the game while part of
    // it is protected (Windows' drivers hold the pages): no traps for writes to it. The game runs
    // then, but textures and effects can be drawn from old data: Linux has its own version.
    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") && !std::getenv("BB_IMAGE_TRAPS")) {
        for (const char* name : {"BB_IMAGE_TRAPS", "BB_LAYER_WATCH", "BB_LAYER_WRITE_TRAPS", "BB_PRIVATE_BAR"}) {
            SetEnvironment(name, "0");
        }
        const char* text = "This is the Windows version, running in Wine or Proton. It flickers and shows wrong "
                           "textures there.\n\nUse the Linux version instead: the AppImage from the same download page.";
        std::fprintf(stderr, "%s\n", text);
        if (window) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Lumines Remastered Recompiled", text, nullptr);
    }
#endif
    const std::vector<std::string> words{Text(Self()),        Text(converted / "boot-linked.bin"),
                                         "--content-profile", Text(converted / "content.bin"),
                                         "--app0",            Text(game.folder),
                                         "--user",            Text(data),
                                         "--timeout",         "0"};
    std::vector<const char*> args;
    for (const std::string& word : words) args.push_back(word.c_str());
    args.push_back(nullptr);

    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args.data());
    SDL_IOStream* out = console ? nullptr : SDL_IOFromFile(Text(log).c_str(), "wb");
    if (out) {
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, out);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    } else {
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_INHERITED);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_INHERITED);
    }
    // SDL's copy of the environment was made before the changes above.
    SDL_Environment* environment = SDL_CreateEnvironment(true);
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
#ifdef _WIN32
    // The game ends with this process, however this one is ended.
    if (const HANDLE job = CreateJobObjectW(nullptr, nullptr)) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job, GetCurrentProcess());
    }
#endif
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    const std::string problem = process ? "" : SDL_GetError();
    SDL_DestroyProperties(props);
    SDL_DestroyEnvironment(environment);
    if (out) SDL_CloseIO(out);
    int code = GameError;
    if (process) {
#ifndef _WIN32
        child_id = std::sig_atomic_t(SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0));
        for (const int signal : {SIGTERM, SIGINT, SIGHUP}) std::signal(signal, PassOn);
#else
        // The game ends with this process, also when it is terminated (the job closes with it).
        const auto id = DWORD(SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0));
        const HANDLE job = CreateJobObjectW(nullptr, nullptr);
        const HANDLE child = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, id);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job && child && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
            AssignProcessToJobObject(job, child);
        }
        if (child) CloseHandle(child);
#endif
        SDL_WaitProcess(process, true, &code);
        SDL_DestroyProcess(process);
#ifndef _WIN32
        if (code == -SIGTERM || code == -SIGINT || code == -SIGHUP) code = 0; // asked to end
#endif
    }
    if (code == 0) return Good;
    std::string text = "The game stopped with an error (" + std::to_string(code) + ").\n";
    if (!problem.empty()) text = "The game could not be started: " + problem + "\n";
    if (const std::string words_ = LastWords(log); !words_.empty()) text += "\n" + words_ + "\n";
    text += "\nThe log is in " + Text(log);
    std::fprintf(stderr, "%s\n", text.c_str());
    if (window) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lumines Remastered Recompiled", text.c_str(), nullptr);
    return GameError;
}
} // namespace

extern "C" int lm_launcher(int argc, char** argv) {
#ifdef _WIN32
    // A windowed program has no console of its own: the one it was started from, unless its output
    // goes to a file or a pipe already.
    if (!GetStdHandle(STD_OUTPUT_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
#endif
    Arguments args;
    if (const int code = Parse(argc, argv, args); code >= 0) return code;
    if (args.data.empty()) args.data = DefaultData();
    std::error_code problem;
    fs::create_directories(args.data, problem);
    args.data = fs::absolute(args.data, problem);
    if (!fs::is_directory(args.data, problem)) {
        const std::string text = "The folder for saves and settings cannot be made:\n" + Text(args.data);
        std::fprintf(stderr, "%s\n", text.c_str());
        if (args.window && !args.prepare) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lumines Remastered Recompiled", text.c_str(), nullptr);
        }
        return ConversionFailed;
    }
    const fs::path converted = args.data / "game";
    SetEnvironment("BB_CONFIG", Text(args.data / "lumines.ini"));
    SetEnvironment("SDL_APP_ID", "LuminesRecomp");
    LmOptions::Load();

    // The game: what the arguments say, or the one of the last time.
    Converter::Game game;
    std::string message;
    const bool asked = !args.game.empty();
    const fs::path place = asked ? fs::absolute(args.game, problem) : Remembered(args.data);
    const Converter::Found found = place.empty() ? Converter::Found::NoGame : Converter::Find(place, game, message);
    if (found == Converter::Found::Yes) {
        StartWindow::Remember(args.data, game.folder);
    }
    const bool windowless = args.prepare || !args.window;
    if (windowless && found != Converter::Found::Yes) {
        if (message.empty()) message = "Say where the game is: --game=FOLDER.";
        // As RecompLauncher reads it, to ask for that folder again.
        if (args.prepare) std::printf("wrong-input game %s\n", message.c_str());
        else std::fprintf(stderr, "%s\n", message.c_str());
        return found == Converter::Found::OtherGame ? OtherGame : NoGame;
    }
    if (args.prepare && Converter::Ready(converted)) {
        // RecompLauncher runs this again after every update, and reads this as nothing to do.
        std::puts("progress 1 Already built");
        return Good;
    }
    if (windowless && !Converter::Ready(converted)) {
        int shown = -1;
        const bool good = Converter::Run(
            game, converted,
            [&](float done) {
                if (const int percent = int(done * 100.0f); percent != shown) {
                    shown = percent;
                    std::printf("progress %.2f Converting the game\n", done); // as RecompLauncher reads it
                    std::fflush(stdout);
                }
            },
            message);
        if (!good) {
            std::fprintf(stderr, "%s\n", message.c_str());
            return ConversionFailed;
        }
    }
    if (args.prepare) {
        std::puts("The game is ready.");
        return Good;
    }
    const bool ready = found == Converter::Found::Yes && Converter::Ready(converted);
    if (args.window && (!ready || LmOptions::Get().start_window)) {
        switch (StartWindow::Show(game, converted, message)) {
        case StartWindow::Result::Closed: return ready || Converter::Ready(converted) ? Good : Cancelled;
        case StartWindow::Result::NoWindow:
            if (!ready) {
                std::fprintf(stderr, "No window can be opened: %s\n%s\n", SDL_GetError(),
                             "Convert the game with --prepare --game=FOLDER, then start with --no-launcher.");
                return NoGame;
            }
            break;
        case StartWindow::Result::Play: break;
        }
        StartWindow::Remember(args.data, game.folder);
    }
    if (args.fullscreen >= 0) SetEnvironment("BB_FULLSCREEN", args.fullscreen ? "1" : "0");
    return Play(game, args.data, converted, args.console, args.window);
}
