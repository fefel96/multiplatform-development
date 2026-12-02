#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <atomic>

#include "save/SaveSystemAPI.h"
#include "input/InputSystemAPI.h"

#if defined(PLATFORM_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <csignal>
#include <conio.h>
#elif defined(PLATFORM_PROSPERO)
#include <kernel.h>
#include <user_service.h>
#endif

namespace
{
    const char* const SAVE_NAME = "player_save";

    std::atomic<bool> g_exitRequested{ false };

#if defined(PLATFORM_PROSPERO)
    bool g_userServiceInitialized = false;

    bool InitializeUserService()
    {
        SceUserServiceInitializeParams params = {};
        params.priority = SCE_KERNEL_PRIO_FIFO_DEFAULT;
        const int32_t result = sceUserServiceInitialize(&params);
        if (result >= 0)
        {
            g_userServiceInitialized = true;
        }
        else if (result == SCE_USER_SERVICE_ERROR_ALREADY_INITIALIZED)
        {
            g_userServiceInitialized = false;
        }
        else
        {
            std::fprintf(stderr, "sceUserServiceInitialize failed with 0x%08x.\n", static_cast<unsigned int>(result));
            return false;
        }

        SceUserServiceUserId initialUser = SCE_USER_SERVICE_USER_ID_INVALID;
        const int32_t initialResult = sceUserServiceGetInitialUser(&initialUser);
        if (initialResult < 0)
        {
            std::fprintf(stderr, "sceUserServiceGetInitialUser failed with 0x%08x.\n", static_cast<unsigned int>(initialResult));
            return false;
        }

        return initialUser != SCE_USER_SERVICE_USER_ID_INVALID;
    }

    void ShutdownUserService()
    {
        if (g_userServiceInitialized)
        {
            sceUserServiceTerminate();
            g_userServiceInitialized = false;
        }
    }
#else
    bool InitializeUserService() { return true; }
    void ShutdownUserService() {}
#endif

#if defined(PLATFORM_WINDOWS)
    BOOL WINAPI ConsoleCtrlHandler(DWORD controlType)
    {
        if (controlType == CTRL_C_EVENT || controlType == CTRL_BREAK_EVENT)
        {
            g_exitRequested.store(true, std::memory_order_relaxed);
            return TRUE;
        }
        return FALSE;
    }
#endif

    void InstallExitHandler()
    {
#if defined(PLATFORM_WINDOWS)
        SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
#endif
    }

    void RemoveExitHandler()
    {
#if defined(PLATFORM_WINDOWS)
        SetConsoleCtrlHandler(ConsoleCtrlHandler, FALSE);
#endif
    }

    bool ShouldReturnToMenu()
    {
        return g_exitRequested.load(std::memory_order_relaxed);
    }

    void ClearExitRequest()
    {
        g_exitRequested.store(false, std::memory_order_relaxed);
    }

    void PrintMenu()
    {
        std::printf("\nMMP course development project\n");
        std::printf("1/Y/Triangle - Save-game controller test\n");
        std::printf("2/A/Cross - Input handling test\n");
        std::printf("0/X/Square - Quit\n");
        std::printf("Select a mode: ");
        std::fflush(stdout);
    }

    /*bool ReadMenuChoice(int& choice)
    {
        char line[32] = {};
        if (std::fgets(line, sizeof(line), stdin) == nullptr)
        {
            return false;
        }

        char* end = nullptr;
        const long value = std::strtol(line, &end, 10);
        while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')
        {
            ++end;
        }

        if (end == line || *end != '\0' || value < 0 || value > 2)
        {
            std::printf("Please enter 0, 1, or 2.\n");
            return true;
        }

        choice = static_cast<int>(value);
        return true;
    }*/

    void SleepForNextUpdate()
    {
#if defined(PLATFORM_WINDOWS)
        Sleep(1);
#elif defined(PLATFORM_PROSPERO)
        sceKernelUsleep(1000);
#endif
    }

    void PrintSaveControls()
    {
        std::printf("\nSave-game controller test\n");
        std::printf("Left shoulder  : decrease score by 1\n");
        std::printf("Right shoulder : increase score by 1\n");
        std::printf("A / Cross      : save current score\n");
        std::printf("Y / Triangle   : load last saved score\n");
        std::printf("B / Circle     : return to the menu\n");
        std::printf("Ctrl+C         : return to the menu\n\n");
    }

    bool SaveScore(SaveData::SaveSystem& saveSystem, uint32_t score)
    {
        SaveData::SaveGame game{};
        game.score = score;

        SaveData::SaveFile file{
            reinterpret_cast<byte*>(&game),
            sizeof(game)
        };

        if (!saveSystem.Save(file, SAVE_NAME))
        {
            std::printf("SAVE FAILED: score %u could not be saved.\n", score);
            return false;
        }

        std::printf("SAVED: score = %u\n", score);
        return true;
    }

    bool LoadScore(SaveData::SaveSystem& saveSystem, uint32_t& score)
    {
        SaveData::SaveFile file = saveSystem.Load(SAVE_NAME);
        if (!file.IsValid() || file.length != sizeof(SaveData::SaveGame))
        {
            std::printf("LOAD FAILED: no valid save game was found.\n");
            saveSystem.Free(file);
            return false;
        }

        SaveData::SaveGame game{};
        std::memcpy(&game, file.data, sizeof(game));
        saveSystem.Free(file);

        score = game.score;
        std::printf("LOADED: score = %u\n", score);
        return true;
    }

    void RunSaveGameTest(SaveData::SaveSystem& saveSystem)
    {
        InputSystem input;
        uint32_t score = 0u;

        LoadScore(saveSystem, score);
        PrintSaveControls();

        bool wasConnected = false;
        bool shouldReturnToMenu = false;

        while (!shouldReturnToMenu)
        {
            input.Update();

            const bool connected = input.IsGamepadConnected();
            if (connected != wasConnected)
            {
                std::printf("Controller: %s\n", connected ? "CONNECTED" : "DISCONNECTED");
                wasConnected = connected;
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::SHOULDER_LEFT,
                Input::InputAction::BUTTON_PRESSED))
            {
                if (score > 0u)
                {
                    --score;
                }

                std::printf("SCORE: %u\n", score);
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::SHOULDER_RIGHT,
                Input::InputAction::BUTTON_PRESSED))
            {
                if (score < (std::numeric_limits<uint32_t>::max)())
                {
                    ++score;
                }

                std::printf("SCORE: %u\n", score);
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::FACE_BUTTON_DOWN,
                Input::InputAction::BUTTON_PRESSED))
            {
                SaveScore(saveSystem, score);
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::FACE_BUTTON_TOP,
                Input::InputAction::BUTTON_PRESSED))
            {
                LoadScore(saveSystem, score);
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::FACE_BUTTON_RIGHT,
                Input::InputAction::BUTTON_PRESSED))
            {
                std::printf("B/Circle pressed; returning to the menu.\n");
                shouldReturnToMenu = true;
            }

            if (ShouldReturnToMenu())
            {
                std::printf("Ctrl+C pressed; returning to the menu.\n");
                shouldReturnToMenu = true;
            }

            SleepForNextUpdate();
        }

        ClearExitRequest();
    }

    void RunInputHandlingTest()
    {
        const Input::GamepadButtons buttons[] =
        {
            Input::GamepadButtons::FACE_BUTTON_TOP,
            Input::GamepadButtons::FACE_BUTTON_DOWN,
            Input::GamepadButtons::FACE_BUTTON_LEFT,
            Input::GamepadButtons::FACE_BUTTON_RIGHT,
            Input::GamepadButtons::DPAD_TOP,
            Input::GamepadButtons::DPAD_DOWN,
            Input::GamepadButtons::DPAD_LEFT,
            Input::GamepadButtons::DPAD_RIGHT,
            Input::GamepadButtons::SHOULDER_LEFT,
            Input::GamepadButtons::SHOULDER_RIGHT
        };

        const char* const buttonNames[] =
        {
            "Y/Triangle", "A/Cross", "X/Square", "B/Circle",
            "Up", "Down", "Left", "Right", "LB/L1", "RB/R1"
        };

        const size_t buttonCount = sizeof(buttons) / sizeof(buttons[0]);
        bool previousButtonStates[sizeof(buttons) / sizeof(buttons[0])] = {};

        InputSystem input;

        std::printf("\nInput handling test\n");
        std::printf("Hold A/Cross to test vibration; press B/Circle or Ctrl+C to return to the menu.\n");

#if defined(PLATFORM_PROSPERO)
        bool shouldReturnToMenu = false;

        while (!shouldReturnToMenu)
        {
            input.Update();

            for (size_t i = 0; i < buttonCount; ++i)
            {
                const bool current = input.QueryGamepadButtonState(
                    buttons[i],
                    Input::InputAction::BUTTON_HOLD);

                if (current != previousButtonStates[i])
                {
                    std::printf("%s: %s\n", buttonNames[i], current ? "ON" : "OFF");
                    std::fflush(stdout);
                    previousButtonStates[i] = current;
                }
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::FACE_BUTTON_DOWN,
                Input::InputAction::BUTTON_HOLD))
            {
                input.ApplyVibrationEffect(20000);
            }
            else
            {
                input.ApplyVibrationEffect(0);
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::FACE_BUTTON_RIGHT,
                Input::InputAction::BUTTON_PRESSED))
            {
                shouldReturnToMenu = true;
            }

            if (ShouldReturnToMenu())
            {
                std::printf("Ctrl+C pressed; returning to the menu.\n");
                shouldReturnToMenu = true;
            }

            SleepForNextUpdate();
        }
#else
        HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
        if (console == INVALID_HANDLE_VALUE || console == nullptr)
        {
            std::fprintf(stderr, "Could not access the console output handle.\n");
            input.ApplyVibrationEffect(0);
            ClearExitRequest();
            return;
        }

        for (size_t i = 0; i < buttonCount; ++i)
        {
            std::printf("%s: OFF\n", buttonNames[i]);
        }

        std::fflush(stdout);

        CONSOLE_SCREEN_BUFFER_INFO consoleInfo = {};
        if (!GetConsoleScreenBufferInfo(console, &consoleInfo))
        {
            std::fprintf(stderr, "Could not read the console screen position.\n");
            input.ApplyVibrationEffect(0);
            ClearExitRequest();
            return;
        }

        const int firstButtonRow = static_cast<int>(consoleInfo.dwCursorPosition.Y) -
            static_cast<int>(buttonCount);

        if (firstButtonRow < 0)
        {
            std::fprintf(stderr, "The console is too small to display button states.\n");
            input.ApplyVibrationEffect(0);
            ClearExitRequest();
            return;
        }

        COORD positions[sizeof(buttons) / sizeof(buttons[0])] = {};

        for (size_t i = 0; i < buttonCount; ++i)
        {
            positions[i].X = static_cast<SHORT>(std::strlen(buttonNames[i]) + 2);
            positions[i].Y = static_cast<SHORT>(firstButtonRow + static_cast<int>(i));
        }

        bool shouldReturnToMenu = false;

        while (!shouldReturnToMenu)
        {
            input.Update();

            for (size_t i = 0; i < buttonCount; ++i)
            {
                const bool current = input.QueryGamepadButtonState(
                    buttons[i],
                    Input::InputAction::BUTTON_HOLD);

                if (current != previousButtonStates[i])
                {
                    const char* text = current ? "ON " : "OFF";
                    DWORD written = 0;

                    if (!WriteConsoleOutputCharacterA(
                        console,
                        text,
                        3,
                        positions[i],
                        &written) || written != 3)
                    {
                        std::fprintf(
                            stderr,
                            "Could not update the %s button state.\n",
                            buttonNames[i]);

                        shouldReturnToMenu = true;
                        break;
                    }

                    previousButtonStates[i] = current;
                }
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::FACE_BUTTON_DOWN,
                Input::InputAction::BUTTON_HOLD))
            {
                input.ApplyVibrationEffect(20000);
            }
            else
            {
                input.ApplyVibrationEffect(0);
            }

            if (input.QueryGamepadButtonState(
                Input::GamepadButtons::FACE_BUTTON_RIGHT,
                Input::InputAction::BUTTON_PRESSED))
            {
                shouldReturnToMenu = true;
            }

            if (ShouldReturnToMenu())
            {
                std::printf("Ctrl+C pressed; returning to the menu.\n");
                shouldReturnToMenu = true;
            }

            SleepForNextUpdate();
        }
#endif

        input.ApplyVibrationEffect(0);
        ClearExitRequest();
    }

    bool PollMenuChoice(InputSystem& input, int& choice)
    {
        for (;;)
        {
            input.Update();

            if (input.QueryGamepadButtonState(Input::GamepadButtons::FACE_BUTTON_LEFT, Input::InputAction::BUTTON_PRESSED))
            {
                choice = 0;
                return true;
            }
            if (input.QueryGamepadButtonState(Input::GamepadButtons::FACE_BUTTON_TOP, Input::InputAction::BUTTON_PRESSED))
            {
                choice = 1;
                return true;
            }
            if (input.QueryGamepadButtonState(Input::GamepadButtons::FACE_BUTTON_DOWN, Input::InputAction::BUTTON_PRESSED))
            {
                choice = 2;
                return true;
            }

#if defined(PLATFORM_WINDOWS)
            if (_kbhit())
            {
                const int key = _getwch();
                if (key == '0')
                {
                    choice = 0;
                    return true;
                }
                if (key == '1')
                {
                    choice = 1;
                    return true;
                }
                if (key == '2')
                {
                    choice = 2;
                    return true;
                }
            }
#endif

            if (ShouldReturnToMenu())
            {
                ClearExitRequest();
                choice = -1;
                return true;
            }

            SleepForNextUpdate();
        }
    }

}

int main()
{
    InstallExitHandler();

    if (!InitializeUserService())
    {
        std::fprintf(stderr, "Could not initialize the PS5 user service.\n");
        RemoveExitHandler();
        ShutdownUserService();
        return 1;
    }

    for (;;)
    {
        int choice = -1;

        PrintMenu();

        InputSystem menuInput;
        if (!PollMenuChoice(menuInput, choice))
        {
            std::printf("\nInput closed; shutting down.\n");
            RemoveExitHandler();
            return 0;
        }

        if (ShouldReturnToMenu())
        {
            ClearExitRequest();
            continue;
        }

        if (choice == 0)
        {
            std::printf("Shutting down ...\n");
            RemoveExitHandler();
            ShutdownUserService();
            return 0;
        }

        if (choice == 2)
        {
            RunInputHandlingTest();
            continue;
        }

        if (choice != 1)
        {
            continue;
        }

        SaveData::SaveSystem saveSystem;

        if (!saveSystem.Initialize())
        {
            std::fprintf(stderr, "Could not initialize the save system.\n");
            ClearExitRequest();
            continue;
        }

        RunSaveGameTest(saveSystem);
        saveSystem.Shutdown();
        ClearExitRequest();
    }
}