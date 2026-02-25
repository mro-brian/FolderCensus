# FolderCensus

A fast, portable Windows utility that counts files and folders and reports total size.

## Features

- **Fast scanning** - Uses optimized Win32 API calls (`FindFirstFileExW` with `FindExInfoBasic` and `FIND_FIRST_EX_LARGE_FETCH`) for maximum enumeration speed
- **Handles massive directories** - Stack-based traversal with no recursion limits; tested on directories with hundreds of thousands of files and terabytes of data
- **Zero interference** - Files are never opened during scanning, only directory entries are read, so FolderCensus will not interfere with other applications
- **Long path support** - Handles paths longer than 260 characters via `\\?\` prefix
- **Portable** - Single executable, no installation required, no external dependencies. Copy anywhere and run.
- **Live progress** - Real-time display of file count, folder count, total size, and elapsed time while scanning
- **Cancellable** - Cancel a running scan at any time
- **Copy results** - Copy individual values (right-click) or all results at once (Copy All button)

## System Requirements

- Windows Vista or later (any modern Windows machine)

## Usage

1. Run `FolderCensus.exe`
2. Enter a folder path or click **Browse** to select one
3. Check or uncheck **Include subfolders** as needed
4. Click **Start**

Results update live as the scan progresses. Click **Cancel** to stop a scan early.

### Copying Results

- **Copy All** button: Copies a formatted summary of all fields to the clipboard
- **Right-click** any value label: Context menu to copy that individual value

## Building from Source

Requires Visual Studio Build Tools (MSVC) or MinGW. No external dependencies - only Windows system libraries are used.

From a **Developer Command Prompt**:

```bat
build.bat
```

Or manually:

```bat
rc.exe /nologo foldercensus.rc
cl.exe /nologo /O2 /W4 /DUNICODE /D_UNICODE foldercensus.c foldercensus.res ^
    /Fe:FolderCensus.exe /link /SUBSYSTEM:WINDOWS ^
    kernel32.lib user32.lib gdi32.lib comctl32.lib ole32.lib uuid.lib shell32.lib shlwapi.lib
```

## Project Files

| File | Description |
|------|-------------|
| `foldercensus.c` | Complete application source (single file, pure C / Win32 API) |
| `foldercensus.rc` | Resource script (icon + manifest) |
| `foldercensus.manifest` | Application manifest (visual styles, DPI awareness) |
| `foldercensus.ico` | Application icon |
| `build.bat` | Build script (auto-detects MSVC or MinGW) |
| `gen_icon.ps1` | PowerShell script used to generate the icon |

## Contact

Brian Hewitt - bhewitt@mrocorp.com
