#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>
#include <shlobj.h>

#include "audio.h"
#include "physics.h"
#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

namespace {

using namespace pinball;

struct AppState {
    HWND hwnd = nullptr;
    PinballGame game;
    PinballRenderer renderer;
    SynthAudio audio;

    bool keyLeftFlipper = false;
    bool keyRightFlipper = false;
    bool keyPlunger = false;
    bool keyNudgeLeft = false;
    bool keyNudgeRight = false;
    bool keyNudgeUp = false;

    bool mouseDraggingPlunger = false;
    float mouseDragStartY = 0.0f;
    float mousePlungerCharge = -1.0f;

    bool isFullscreen = false;
    WINDOWPLACEMENT savedPlacement{};
    DWORD savedStyle = 0;

    int64_t lastSavedHighScore = 0;
    std::wstring highScorePath;
};

AppState* g_app = nullptr;

std::wstring getHighScoreFilePath() {
    wchar_t pathBuf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, pathBuf))) {
        std::wstring dir = std::wstring(pathBuf) + L"\\SpaceCadetPinball";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\highscore.txt";
    }
    return L"highscore.txt";
}

void loadHighScore(AppState& app) {
    app.highScorePath = getHighScoreFilePath();
    HANDLE hFile = CreateFileW(app.highScorePath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        app.lastSavedHighScore = app.game.highScore();
        return;
    }
    char buf[128] = {};
    DWORD bytesRead = 0;
    if (ReadFile(hFile, buf, sizeof(buf) - 1, &bytesRead, nullptr) && bytesRead > 0) {
        std::string raw(buf, bytesRead);
        int64_t parsed = PinballGame::parseHighScoreText(raw);
        if (parsed > 0) {
            app.game.setHighScore(parsed);
        }
    }
    CloseHandle(hFile);
    app.lastSavedHighScore = app.game.highScore();
}

void saveHighScoreIfChanged(AppState& app) {
    int64_t cur = app.game.highScore();
    if (cur <= app.lastSavedHighScore || app.highScorePath.empty()) return;

    HANDLE hFile = CreateFileW(app.highScorePath.c_str(), GENERIC_WRITE, 0,
                               nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return;

    std::string data = PinballGame::serializeHighScore(cur);
    DWORD written = 0;
    WriteFile(hFile, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    CloseHandle(hFile);
    app.lastSavedHighScore = cur;
}

void enableWin11DarkTitleBar(HWND hwnd) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto fn = reinterpret_cast<DwmSetWindowAttributeFn>(
        reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")));
    if (fn) {
        BOOL dark = TRUE;
        // DWMWA_USE_IMMERSIVE_DARK_MODE = 20 (Windows 10 2004+ / Windows 11)
        fn(hwnd, 20, &dark, sizeof(dark));
    }
    FreeLibrary(dwm);
}

void enablePerMonitorDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    auto fn = reinterpret_cast<SetDpiCtxFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));
    if (fn) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = (HANDLE)-4
        fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
    }
}

void toggleFullscreen(AppState& app) {
    HWND hwnd = app.hwnd;
    if (!app.isFullscreen) {
        app.savedStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
        app.savedPlacement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(hwnd, &app.savedPlacement);
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongPtrW(hwnd, GWL_STYLE, app.savedStyle & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(hwnd, HWND_TOP,
                         mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            app.isFullscreen = true;
        }
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, app.savedStyle);
        SetWindowPlacement(hwnd, &app.savedPlacement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        app.isFullscreen = false;
    }
}

void handleKeyEvent(AppState& app, WPARAM vk, bool down, bool isRepeat) {
    switch (vk) {
        case 'Z':
        case VK_LEFT:
        case VK_LSHIFT:
            app.keyLeftFlipper = down;
            break;
        case VK_OEM_2: // '/' key
        case VK_RIGHT:
        case VK_RSHIFT:
            app.keyRightFlipper = down;
            break;
        case VK_SPACE:
            if (down && !isRepeat &&
                (app.game.mode() == GameMode::Attract || app.game.mode() == GameMode::GameOver)) {
                app.game.startNewGame();
                app.keyPlunger = false;
            } else {
                app.keyPlunger = down;
            }
            break;
        case VK_DOWN:
            app.keyPlunger = down;
            break;
        case VK_RETURN:
            if (down && !isRepeat &&
                (app.game.mode() == GameMode::Attract || app.game.mode() == GameMode::GameOver)) {
                app.game.startNewGame();
            }
            break;
        case 'X':
            app.keyNudgeRight = down;
            break;
        case VK_OEM_PERIOD:
            app.keyNudgeLeft = down;
            break;
        case VK_UP:
            app.keyNudgeUp = down;
            break;
        case 'P':
            if (down && !isRepeat) {
                app.game.togglePause();
            }
            break;
        case 'M':
            if (down && !isRepeat) {
                app.audio.toggleMute();
            }
            break;
        case VK_F2:
        case 'R':
            if (down && !isRepeat) {
                app.game.startNewGame();
            }
            break;
        case VK_F11:
            if (down && !isRepeat) {
                toggleFullscreen(app);
            }
            break;
        case VK_ESCAPE:
            if (down && !isRepeat) {
                if (app.isFullscreen) {
                    toggleFullscreen(app);
                } else if (app.game.mode() == GameMode::Playing || app.game.mode() == GameMode::Paused) {
                    app.game.togglePause();
                }
            }
            break;
        default:
            break;
    }
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppState* app = g_app;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1; // Prevent flicker; we redraw entire client area

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (app) {
                bool isRepeat = (lParam & (1 << 30)) != 0;
                handleKeyEvent(*app, wParam, true, isRepeat);
                if (wParam == VK_F10 || wParam == VK_MENU) return 0;
            }
            return 0;

        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (app) {
                handleKeyEvent(*app, wParam, false, false);
            }
            return 0;

        case WM_KILLFOCUS:
            if (app) {
                app->keyLeftFlipper = false;
                app->keyRightFlipper = false;
                app->keyPlunger = false;
                app->keyNudgeLeft = false;
                app->keyNudgeRight = false;
                app->keyNudgeUp = false;
                app->mouseDraggingPlunger = false;
                app->mousePlungerCharge = -1.0f;
            }
            return 0;

        case WM_LBUTTONDOWN:
            if (app) {
                if (app->game.mode() == GameMode::Attract || app->game.mode() == GameMode::GameOver) {
                    app->game.startNewGame();
                    return 0;
                }
                RECT rc{};
                GetClientRect(hwnd, &rc);
                Vec2 logical{};
                if (app->renderer.clientToLogical(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
                                                  rc.right - rc.left, rc.bottom - rc.top, logical)) {
                    // Clicking/dragging in the shooter lane controls the plunger
                    if (logical.x >= 472.0f && logical.x <= 536.0f && logical.y >= 640.0f) {
                        app->mouseDraggingPlunger = true;
                        app->mouseDragStartY = logical.y;
                        app->mousePlungerCharge = 0.08f;
                        SetCapture(hwnd);
                    }
                }
            }
            return 0;

        case WM_MOUSEMOVE:
            if (app && app->mouseDraggingPlunger) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                Vec2 logical{};
                if (app->renderer.clientToLogical(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
                                                  rc.right - rc.left, rc.bottom - rc.top, logical)) {
                    float pull = (logical.y - app->mouseDragStartY) / 95.0f;
                    app->mousePlungerCharge = std::max(0.05f, std::min(1.0f, pull + 0.08f));
                }
            }
            return 0;

        case WM_LBUTTONUP:
            if (app && app->mouseDraggingPlunger) {
                app->mouseDraggingPlunger = false;
                app->mousePlungerCharge = -1.0f;
                ReleaseCapture();
            }
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (app) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                app->renderer.render(dc, rc.right - rc.left, rc.bottom - rc.top,
                                     app->game, app->audio.isMuted());
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = 560;
            mmi->ptMinTrackSize.y = 600;
            return 0;
        }

        case WM_DESTROY:
            if (app) {
                saveHighScoreIfChanged(*app);
            }
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    enablePerMonitorDpiAwareness();
    timeBeginPeriod(1);

    AppState app;
    g_app = &app;
    loadHighScore(app);

    const wchar_t* kClassName = L"SpaceCadetPinballWin11Class";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    wc.hIconSm = LoadIconW(hInstance, MAKEINTRESOURCEW(101));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;

    if (!RegisterClassExW(&wc)) {
        timeEndPeriod(1);
        return 1;
    }

    // Choose comfortable initial window size fitting inside the current monitor work area
    RECT workArea{0, 0, 1920, 1040};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int maxH = static_cast<int>((workArea.bottom - workArea.top) * 0.90f);
    int maxW = static_cast<int>((workArea.right - workArea.left) * 0.90f);
    float aspect = CANVAS_W / CANVAS_H;

    int clientH = std::min(900, std::max(640, maxH - 48));
    int clientW = static_cast<int>(std::round(clientH * aspect));
    if (clientW > maxW - 32) {
        clientW = maxW - 32;
        clientH = static_cast<int>(std::round(clientW / aspect));
    }

    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT winRect{0, 0, clientW, clientH};
    AdjustWindowRect(&winRect, style, FALSE);
    int winW = winRect.right - winRect.left;
    int winH = winRect.bottom - winRect.top;
    int posX = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    int posY = workArea.top + ((workArea.bottom - workArea.top) - winH) / 2;

    app.hwnd = CreateWindowExW(
        0, kClassName,
        L"3D Space Cadet Pinball - Windows 11 64-Bit",
        style, posX, posY, winW, winH,
        nullptr, nullptr, hInstance, nullptr);

    if (!app.hwnd) {
        timeEndPeriod(1);
        return 1;
    }

    enableWin11DarkTitleBar(app.hwnd);

    if (!app.renderer.init(app.hwnd)) {
        MessageBoxW(app.hwnd, L"Failed to initialize GDI+ graphics engine.", L"Space Cadet Pinball", MB_ICONERROR);
        DestroyWindow(app.hwnd);
        timeEndPeriod(1);
        return 1;
    }

    app.audio.init(); // Gracefully continues silently if system has no audio device

    ShowWindow(app.hwnd, nCmdShow);
    UpdateWindow(app.hwnd);

    LARGE_INTEGER freq{};
    LARGE_INTEGER lastTime{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&lastTime);

    MSG msg{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        float dt = static_cast<float>(now.QuadPart - lastTime.QuadPart) / static_cast<float>(freq.QuadPart);
        lastTime = now;

        // Build input snapshot
        InputState input{};
        input.leftFlipper = app.keyLeftFlipper;
        input.rightFlipper = app.keyRightFlipper;
        input.plungerHold = app.keyPlunger;
        input.nudgeLeft = app.keyNudgeLeft;
        input.nudgeRight = app.keyNudgeRight;
        input.nudgeUp = app.keyNudgeUp;
        input.mousePlungerCharge = app.mousePlungerCharge;

        app.game.update(dt, input);

        // Drain synthesized sound queue
        auto sounds = app.game.consumeSounds();
        for (SoundEvent ev : sounds) {
            app.audio.play(ev);
        }

        // Persist new high scores immediately
        saveHighScoreIfChanged(app);

        // Render frame
        HDC dc = GetDC(app.hwnd);
        if (dc) {
            RECT rc{};
            GetClientRect(app.hwnd, &rc);
            app.renderer.render(dc, rc.right - rc.left, rc.bottom - rc.top,
                                app.game, app.audio.isMuted());
            ReleaseDC(app.hwnd, dc);
        }

        // Frame pacing (~120 Hz max loop cadence, low idle CPU)
        Sleep(8);
    }

    app.audio.shutdown();
    app.renderer.shutdown();
    g_app = nullptr;
    timeEndPeriod(1);
    return static_cast<int>(msg.wParam);
}
