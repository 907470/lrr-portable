// SPDX-License-Identifier: LGPL-3.0-or-later
/* The native process entry (ADR 0007): builds the Win32 command line from
 * argv and calls the units' WinMain (gods98/main.c), as the Windows loader
 * does for the shipped LegoRR.exe. miniwin supplies the window and the
 * message pump over SDL3.
 *
 * The command line keeps the program name first, as GetCommandLineA returns
 * it, in Windows form (quoted, with backslash separators): WinMain takes the program
 * name after the last backslash and opens <name>0.wad, <name>1.wad, ... in
 * the working directory. The rest goes to WinMain as lpCmdLine, so the
 * shipped exe's flags (-best, -window, -nosound, -debug, ...) work
 * unchanged.
 *
 * Before WinMain it reads the port's configuration file (config.h), as
 * isle-portable's IsleApp does before it starts the game: --ini <path>
 * names the file, which otherwise lives in the preference directory. The
 * option does not reach WinMain.
 *
 * A launcher (RecompLauncher, a script, a Steam shortcut) can pass two more
 * options, which do not reach WinMain either: --game <folder> reads the game
 * data (the WADs and Data) from that folder in place of legorr:diskpath, for
 * the run only (config.h, LRR_SetSetting), and --data <folder> keeps
 * everything the port writes in that one folder (config.h, LRR_LoadConfig).
 * Without them nothing changes.
 *
 * --version prints the port's version (lrr_version.h, written by
 * tools/version.cmake; docs/releasing.md) and exits; every run also logs it
 * at start-up. */
#include <SDL3/SDL.h>
#if defined(__ANDROID__) || defined(__3DS__) || defined(IOS)
/* SDL_main.h renames main to SDL_main. On Android, SDL's activity calls it
 * from libLegoRR.so. On iOS, SDL supplies the process's main, which starts
 * UIKit's application and calls SDL_main from its launch handler; without
 * the include there is no UIApplication, so no window. On the 3DS, SDL supplies the process's main
 * (SDL_RunApp), which calls osSetSpeedupEnable(true) before SDL_main: a
 * New 3DS runs the game at 804 MHz with its L2 cache, not at 268 MHz
 * without one. Keep it here; without it the game runs at a third of the
 * CPU's speed. Other platforms keep this main as their entry. */
#include <SDL3/SDL_main.h>
#endif

#include <miniwin/windows.h>
#include <miniwin/miniwindevice.h>

#include "platform/native/config.h"
#ifdef IOS
#include "gods98/files_native.h"
#include "library/asset_report.h" // [library:filesystem] the folder report in the log
#include "library/game_folder.h"  // [library:filesystem] where the library code looks for files
#include "library/mods.h"  // [divergence:mods] the game versions in Mods
#include "platform/native/ios/launcher.h"
#include "platform/native/ios/startup.h"
#endif
#ifdef __3DS__
#include "platform/native/3ds/apthooks.h"
#endif

#include "lrr_version.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int cmdShow);

/* GetCommandLineA's string (seam_stubs.cpp). */
extern "C" char* seam_command_line;

namespace {

std::string g_commandLine;

/* Quotes an argument that holds a blank, as the Windows shell does. */
std::string QuoteArgument(const char* arg)
{
    std::string text(arg);
    if (text.find_first_of(" \t") == std::string::npos) return text;
    return "\"" + text + "\"";
}

} // namespace

int main(int argc, char** argv)
{
    std::string arguments;
    const char* iniPath = NULL;
    const char* gamePath = NULL;
    const char* dataPath = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("lrr-portable %s\n", LRR_VERSION);
            return 0;
        }
        if (strcmp(argv[i], "--ini") == 0 && i + 1 < argc) {
            iniPath = argv[++i];
            continue;
        }
        if (strcmp(argv[i], "--game") == 0 && i + 1 < argc) {
            gamePath = argv[++i];
            continue;
        }
        if (strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
            dataPath = argv[++i];
            continue;
        }
        if (!arguments.empty()) arguments += ' ';
        arguments += QuoteArgument(argv[i]);
    }
#if defined(__EMSCRIPTEN__) || defined(__3DS__) || defined(__ANDROID__)
    /* The web build's argv[0] is "./this.program", Android's is
     * "app_process", and the 3DS's is the .3dsx's path
     * (sdmc:/3ds/LegoRR.3dsx, under any name the user gave it) or nothing at
     * all for a .cia; WinMain names the WADs after the program, so it gets a
     * relative LegoRR, as a native run from its game directory does. */
    std::string program = "./LegoRR";
#else
    std::string program = argc > 0 ? argv[0] : "LegoRR.exe";
    /* A program started from PATH (the Flatpak's command, or LegoRR on an
     * installed system) has a bare argv[0]. Windows always puts a path in
     * the command line, and WinMain relies on it: it takes the name after
     * the last backslash, so without one it keeps the opening quote and
     * then cuts the name at it, leaving no name and no WADs. */
    if (program.find('/') == std::string::npos) program = "./" + program;
#endif
    for (char& c : program) {
        if (c == '/') c = '\\';
    }
    /* Quoted, as the Windows shell starts a program: WinMain ends the
     * program name at the first quote. */
    g_commandLine = "\"" + program + "\"";
    if (!arguments.empty()) g_commandLine += " " + arguments;
    seam_command_line = &g_commandLine[0];

#ifdef __EMSCRIPTEN__
    /* WinMain blocks on a worker (-sPROXY_TO_PTHREAD). A WebGL canvas
     * shows a frame only when its thread returns to the browser, which
     * WinMain never does, so SDL renders in software and presents each
     * frame on the page's canvas from the main browser thread. */
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, SDL_SOFTWARE_RENDERER);
#endif
#ifdef __ANDROID__
    /* The game is landscape. SDL lets a resizable window take any
     * orientation, and the activity's own landscape setting with it. */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
    SDL_SetAppMetadata("LRR Portable", LRR_VERSION, NULL);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init: %s", SDL_GetError());
        return 1;
    }
#ifdef IOS
    /* LegoRR.log in the app's folder in the Files app: an iPhone shows no
     * console, and the game exits quietly when something is missing. */
    IOS_StartLogFile();
#endif
    SDL_Log("lrr-portable %s", LRR_VERSION);
    if (!LRR_LoadConfig(iniPath, dataPath)) {
        SDL_Quit();
        return 1;
    }
    if (gamePath != NULL && gamePath[0] != '\0') {
        SDL_Log("Game folder \"%s\" (--game)", gamePath);
        LRR_SetSetting(LRR_SETTING_DISKPATH, gamePath);
    }
#ifdef IOS
    /* Without the game's data the units exit at once and say nothing
     * (gods98/files.c: the registry's message is a stub), which on an iPhone
     * looks like an app that does nothing. Say so, and offer to copy it. */
    if (!IOS_EnsureGameFiles(files_native_disk_path())) {
        SDL_Quit();
        return 0;
    }
    /* [divergence:mods] With game versions in Documents/Mods (Baz's Mod), ask
     * which to play before anything loads: the WADs are mounted at start-up.
     * Each version keeps its saves in its own folder. */
    {
        const std::string folder = files_native_disk_path() ? files_native_disk_path() : "";
        const std::vector<std::string> mods = mods_scan(folder);
        if (!mods.empty()) {
            std::string pick;
            if (!IOS_RunLauncher(mods, mods_last(folder, mods), &pick)) {
                SDL_Quit();
                return 0;
            }
            mods_remember(folder, pick);
            mods_set_active(pick.c_str());
            if (!pick.empty() && files_native_save_path() != NULL) {
                std::string saves = files_native_save_path();
                if (!saves.empty() && saves.back() != '/' && saves.back() != '\\') saves += '/';
                saves += pick + "/";
                if (SDL_CreateDirectory(saves.c_str())) LRR_SetSetting(LRR_SETTING_SAVEPATH, saves.c_str());
            }
            SDL_Log("Mod: %s", pick.empty() ? "none (the original game)" : pick.c_str());
        }
    }
#endif
    /* Which folders the port looks in, and what it found in them: the Music
     * folder, and MM, where Pak Tool unpacks. In the log. */
    game_folder_set(files_native_disk_path());
    asset_report_startup(game_folder_get());
#ifdef __3DS__
    /* Sleep, the HOME menu and exit reach the game as its application
     * lifecycle (lifecycle.h). */
    N3DS_SetupAptHooks();
#endif
    /* WinMain creates its window before it lists the 3D devices, and
     * miniwin lists its OpenGL devices only on an OpenGL window. */
    const char* device = LRR_GetDisplayConfig()->device;
    if (LRR_UseOpenGLWindow(device, LRR_Default3DDevice())) {
        SDL_Log("The 3D device is expected to be an OpenGL device: creating an OpenGL window");
        Miniwin_SetOpenGLWindows(true);
    }
    int result = WinMain(NULL, NULL, const_cast<LPSTR>(arguments.c_str()), SW_SHOWNORMAL);
    SDL_Quit();
    return result;
}
