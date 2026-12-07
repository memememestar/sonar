# EchoPulse for Windows, ready to run

Nothing to install (Java is included): download, unzip, double-click.

1. Download **[EchoPulse-windows.zip](EchoPulse-windows.zip)** (about 44 MB): open it on GitHub and click
   **Download raw file** (the down-arrow button, top right). You need to be signed in to GitHub with access to this repo.
2. Right-click the zip, choose **Extract All…**, and open the `EchoPulse` folder.
3. Double-click **EchoPulse.exe**. If Windows says "Windows protected your PC", click **More info › Run anyway**
   (the app isn't signed by a company).

Keep `EchoPulse.exe` together with the `app` and `runtime` folders next to it. You can make a desktop shortcut to it.
For live use, allow the microphone: **Settings › Privacy & security › Microphone › "Let desktop apps access your microphone"**.

Only the zip is stored here, not an unzipped copy, to keep the repo small for everyone who clones it.

## How it was made

Built on a Mac: the `desktop/` code compiled for Java 17, bundled with the official Eclipse Temurin 17 Java runtime for
Windows, plus a small `EchoPulse.exe` starter (`build-tools/echopulse-launcher.c`, cross-compiled with MinGW-w64).
The **Check ready-made EchoPulse.exe** workflow starts it on a clean Windows machine after each change to this folder.
To rebuild on a Mac with Homebrew `openjdk` and `mingw-w64`: `windows/build-tools/build-on-mac.sh`
(on Windows, `desktop/build-windows-exe.bat` does the same with jpackage).
