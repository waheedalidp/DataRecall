# DataRecall release candidate user guide

## Retrieve a private build

1. Sign in to GitHub with an account that has access to the private DataRecall repository.
2. Open the final PR and its successful Actions run. Select the platform artifact. Unzip the outer Actions download so the inner release archive and its .sha256 file are in the same folder.
3. Compare the inner archive's SHA-256 against its checksum file before extracting it. The comparison detects download corruption or a substituted archive. Trust in the checksum depends on the trusted GitHub run.

Windows PowerShell:

```powershell
Get-FileHash .\DataRecall-v1.0.0-Windows-x64.zip -Algorithm SHA256
Get-Content .\DataRecall-v1.0.0-Windows-x64.zip.sha256
Expand-Archive .\DataRecall-v1.0.0-Windows-x64.zip -DestinationPath .\DataRecall-rc
Set-Location .\DataRecall-rc\DataRecall
```

Linux:

```sh
sha256sum -c DataRecall-v1.0.0-Linux-x64.tar.gz.sha256
mkdir release
tar -xzf DataRecall-v1.0.0-Linux-x64.tar.gz -C release
cd release/DataRecall
```

## Windows x64 laptop

The ZIP includes the OpenSSL x64 DLLs and uses Windows Imaging Component for images. The Microsoft Visual C++ x64 runtime may need installation from the [official Microsoft download](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist). Use Windows PowerShell 5.1 for the launcher. The app starts without elevation. Hosted Windows CI verifies its own runner image. The owner's Windows 10 runtime and particular patches remain a separate compatibility test. The executable and launcher are unsigned candidates. Windows can warn or block them under local policy. Follow the owner's existing security policy and verify the official checksum.

Create or choose a directory in your user profile where only your account is authorized to access app data. From the extracted folder use:

```powershell
New-Item -ItemType Directory -Path "$env:LOCALAPPDATA\DataRecall" -Force
.\Start-DataRecall.ps1 -DemoParent "$env:LOCALAPPDATA\DataRecall"
```

The launcher creates a new ACL-protected synthetic child. To reopen it after shutdown, use the previously printed synthetic workspace path and run:

```powershell
.\Start-DataRecall.ps1 -Config "PRIVATE\datarecall-synthetic-...\synthetic.dashboard.json"
```

## Linux x86-64 VM

The Linux archive is built on Debian 13 and uses the x86-64 glibc 2.41 ABI and current Debian 13 runtime libraries. Install official distribution packages libssl3t64, libsqlite3-0, libpng16-16t64 and libjpeg62-turbo. Use Linux kernel 5.6 or later with openat2 enabled and /proc mounted. The guarded scanner uses local filesystem capabilities. Filesystems with unsupported mount crossings or identities can yield coverage gaps. Compatibility with older distributions or other architectures requires a separate build and test.

```sh
mkdir -m 700 "$HOME/DataRecall-private"
./Start-DataRecall.sh --demo "$HOME/DataRecall-private"
```

To reopen, run `./Start-DataRecall.sh --config PRIVATE/datarecall-synthetic-.../synthetic.dashboard.json`.

## Dashboard and controls

Open exactly the loopback URL printed by the launcher and enter the separately printed passcode. Keep the terminal private. Ctrl+C requests shutdown. Wait for the terminal to return. An authorized in-flight check can take time to cancel. A restart uses a new passcode and retains saved reports. Use port argument `-Port 8766` on Windows or append `8766` after the Linux demo parent if 8765 is in use. For an existing configuration edit its port locally while the process is stopped.

For a local real-use setup, copy examples/phase9-dashboard.example.json into your private directory, edit absolute paths and approved IDs, and start with the existing-configuration option. Select only directories you own or are expressly authorized to check. Keep the database, configurations, references, and credentials outside selected scan roots. See the [demonstration](DEMONSTRATION_GUIDE.md).

If a DLL is missing, verify complete extraction and the Microsoft runtime prerequisite. If Linux reports a shared library error, run ldd on the extracted executable to identify the missing distribution runtime. Login resets at restart. UNKNOWN can mean a missing root, unavailable agent, visual candidate, cancellation, or other coverage gap. Review evidence before drawing conclusions.
