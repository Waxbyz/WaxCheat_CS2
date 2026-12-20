#include <chrono>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>
#include <Windows.h>
#include <TlHelp32.h>
#include "Memory.hpp"
#include "OffsetUpdater.hpp"
#include "features/Glow.hpp"
#include "features/AntiFlash.hpp"

bool g_enabled = true;
std::thread* g_workerThread = nullptr;
std::mutex g_cleanupMutex;
bool g_cleaned_up = false;

void CleanupEverything() {
    std::lock_guard<std::mutex> lock(g_cleanupMutex);

    if (!g_cleaned_up) {
        g_enabled = false;

        std::cout << "[+] Stopping worker thread...\n";
        if (g_workerThread && g_workerThread->joinable()) {
            g_workerThread->join();
        }
        g_workerThread = nullptr;

        std::cout << "[+] Cleaning up handles and driver (hijacking::exit)...\n";
        hijacking::exit(false);

        g_cleaned_up = true;
        std::cout << "[+] Cleanup completed successfully.\n";
    }
}

BOOL WINAPI ConsoleCtrlHandler(DWORD dwCtrlType) {
    switch (dwCtrlType) {
        case CTRL_CLOSE_EVENT:
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
            std::cout << "[!] Console close signal received. Cleaning up...\n";
            CleanupEverything();
            return TRUE;
    }
    return FALSE;
}

uintptr_t GetModuleBaseAddress(DWORD pid, const wchar_t* moduleName, size_t* outSize = nullptr) {
    if (!pid || !moduleName) return 0;

    uintptr_t moduleBase = 0;
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);

    if (hSnap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W modEntry{};
        modEntry.dwSize = sizeof(modEntry);

        if (Module32FirstW(hSnap, &modEntry)) {
            do {
                if (_wcsicmp(modEntry.szModule, moduleName) == 0) {
                    moduleBase = reinterpret_cast<uintptr_t>(modEntry.modBaseAddr);
                    if (outSize) *outSize = static_cast<size_t>(modEntry.modBaseSize);
                    break;
                }
            } while (Module32NextW(hSnap, &modEntry));
        }
        CloseHandle(hSnap);
    }

    return moduleBase;
}

void PrintLogo() {
    SetConsoleOutputCP(CP_UTF8);

    std::cout << R"(
    ██╗    ██╗ █████╗ ██╗  ██╗ ██████╗██╗  ██╗███████╗ █████╗ ████████╗███████╗
    ██║    ██║██╔══██╗╚██╗██╔╝██╔════╝██║  ██║██╔════╝██╔══██╗╚══██╔══╝██╔════╝
    ██║ █╗ ██║███████║ ╚███╔╝ ██║     ███████║█████╗  ███████║   ██║   ███████╗
    ██║███╗██║██╔══██║ ██╔██╗ ██║     ██╔══██║██╔══╝  ██╔══██║   ██║   ╚════██║
    ╚███╔███╔╝██║  ██║██╔╝ ██╗╚██████╗██║  ██║███████╗██║  ██║   ██║   ███████║
     ╚══╝╚══╝ ╚═╝  ╚═╝╚═╝  ╚═╝ ╚═════╝╚═╝  ╚═╝╚══════╝╚═╝  ╚═╝   ╚═╝   ╚══════╝
    )" << '\n';

    std::cout << "Made by Waxby\n\n";
}

int main() {
    if (!SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE)) {
        std::cerr << "[-] Error: failed to set console control handler.\n";
        return 1;
    }

    PrintLogo();

    DWORD pid = 0;
    uintptr_t client_dll_base = 0;
    size_t client_dll_size = 0;
    bool window_found_logged = false;
    bool module_fail_logged = false;

    while (g_enabled) {
        if (HWND hwnd = FindWindowA(nullptr, "Counter-Strike 2")) {
            GetWindowThreadProcessId(hwnd, &pid);
        } else {
            pid = 0;
        }

        if (pid && !window_found_logged) {
            std::cout << "[+] Process found! PID: " << pid << "\n";
            window_found_logged = true;
        }

        if (pid) {
            client_dll_base = GetModuleBaseAddress(pid, L"client.dll", &client_dll_size);
            if (client_dll_base) {
                std::cout << "[+] client.dll found! Base: 0x"
                          << std::hex << std::uppercase << client_dll_base
                          << std::dec << "\n";
                if (hijacking::init(WRITE | READ, "Counter-Strike 2", false) != 1) {
                    std::cerr << "[-] Error: hijacking::init failed.\n";
                    hijacking::exit(false);
                    return 1;
                }
                hijacking::setClientModule(client_dll_base, client_dll_size);
                offset_updater::UpdateAll();
                break;
            } else if (!module_fail_logged) {
                std::cout << "[~] Waiting for client.dll to load...\n";
                module_fail_logged = true;
            }
        } else if (window_found_logged || module_fail_logged) {
            std::cout << "[-] Game window lost, searching again...\n";
            pid = 0;
            client_dll_base = 0;
            window_found_logged = false;
            module_fail_logged = false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }

    if (!client_dll_base || !g_enabled) {
        CleanupEverything();
        return 0;
    }

    std::cout << "[+] Starting worker thread (END = exit)...\n";

    std::thread worker_thread([&]() {
        Glow glow(client_dll_base);
        AntiFlash antiFlash(client_dll_base);

        while (g_enabled) {
            glow.Update();
            antiFlash.Update();
        }
    });
    g_workerThread = &worker_thread;

    while (g_enabled) {
        if (GetAsyncKeyState(VK_END) & 1) {
            std::cout << "[!] END key pressed, shutting down...\n";
            g_enabled = false;
        }

        if (!FindWindowA(nullptr, "Counter-Strike 2")) {
            std::cout << "[-] Game window closed, shutting down...\n";
            g_enabled = false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    CleanupEverything();

    std::cout << "[+] Exited cleanly.\n";
    return 0;
}