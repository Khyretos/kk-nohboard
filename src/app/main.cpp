#include "app.h"
#include "platform/door.h"
#include "platform/platform.h"

#include <SDL3/SDL_main.h>

#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {
// Gives the text a place to appear: on Windows a program with windows has none.
void openConsole() {
#ifdef _WIN32
    HANDLE out = GetStdHandle(STD_ERROR_HANDLE);
    if (out && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN) return; // it goes to a file
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) AllocConsole();
    if (std::freopen("CONOUT$", "w", stdout) && std::freopen("CONOUT$", "w", stderr)) SetConsoleOutputCP(CP_UTF8);
#endif
}

const char* const kHelp = "KK NohBoard " KK_VERSION "\n"
                          "Shows your keyboard and mouse on the screen.\n\n"
                          "  --panel       open the control panel at the start\n"
                          "  --data DIR    keep settings and keyboards in another folder\n"
                          "  --debug       tell what the program does, never which keys are pressed\n"
                          "  --version     show the version\n\n"
                          "For pictures: --shot FILE.png [--of board|menu|panel|prompts] [--view layouts|look|edit|settings]\n"
                          "  [--theme kompas-dark|kompas-light|dark|light] [--keys 65,83] [--size 1120x860]\n";
}

int main(int argc, char** argv) {
    kk::App::Options o;
    o.shotOf = "panel";
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--panel") o.panel = true;
        else if (a == "--debug") o.debug = true;
        else if (a == "--data") o.data = kk::fromUtf8(next());
        else if (a == "--shot") o.shot = kk::fromUtf8(next());
        else if (a == "--of") o.shotOf = next();
        else if (a == "--view") o.view = next();
        else if (a == "--theme") o.theme = next();
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &o.width, &o.height);
        else if (a == "--keys") {
            std::string k = next();
            for (char* t = std::strtok(k.data(), ","); t; t = std::strtok(nullptr, ",")) o.keys.push_back(std::atoi(t));
        } else {
            std::fputs(a == "--version" ? "KK NohBoard " KK_VERSION "\n" : kHelp, stdout);
            return a == "--version" || a == "--help" || a == "-h" ? 0 : 2;
        }
    }

    if (o.debug) openConsole();
    if (o.shot.empty() && kk::Door::knock(o.data.empty() ? kk::dataDir() : o.data)) {
        if (o.debug) std::fputs("The keyboard that was hidden is shown again.\n", stderr);
        return 0;
    }

    SDL_SetAppMetadata("KK NohBoard", KK_VERSION, "kk-nohboard");
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); // logging out must not wait for a question
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1"); // SDL would hold it off, which also wakes a dark screen
#ifdef __linux__
    // Wayland doesn't let a program place its own windows or keep them on top, and that is what this
    // one is for. X11 programs may, also on a Wayland desktop. SDL_VIDEO_DRIVER=wayland changes it.
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "x11,wayland", SDL_HINT_DEFAULT);
#endif
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "Can't start the graphics: %s\n", SDL_GetError());
        return 1;
    }
    kk::endWithDesktop();
    int code = 1;
    try {
        code = kk::App(std::move(o)).run();
    } catch (const std::exception& e) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KK NohBoard", e.what(), nullptr);
    }
    SDL_Quit();
    return code;
}
