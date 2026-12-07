/* EchoPulse.exe: starts the bundled Java runtime with the app, like jpackage's launcher.
   Layout next to this .exe:  runtime\bin\javaw.exe   app\EchoPulseDesktop.jar */
#include <windows.h>
#include <wchar.h>
int WINAPI wWinMain(HINSTANCE h, HINSTANCE p, PWSTR args, int show) {
    wchar_t dir[MAX_PATH], cmd[4 * MAX_PATH], java[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, dir, MAX_PATH);
    while (n > 0 && dir[n - 1] != L'\\') n--;
    dir[n] = 0;
    swprintf(java, MAX_PATH, L"%lsruntime\\bin\\javaw.exe", dir);
    swprintf(cmd, 4 * MAX_PATH, L"\"%ls\" -jar \"%lsapp\\EchoPulseDesktop.jar\" %ls", java, dir, args);
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(java, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        MessageBoxW(NULL, L"Could not start the bundled Java runtime.\nKeep EchoPulse.exe together with its 'runtime' and 'app' folders.",
                    L"EchoPulse", MB_ICONERROR);
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return (int)code;
}
