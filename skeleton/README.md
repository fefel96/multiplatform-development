# MMP Course Development Project

*Students*

- <UID> - Firstname Lastname
- <UID> - Firstname Lastname
- <UID> - Firstname Lastname
- <UID> - Firstname Lastname

## Input system

The shared `InputSystem` API lives in `src/input/InputSystemAPI.h`; native polling is
implemented in `src/input/InputSystem.cpp`. The current Windows backend uses XInput
and polls controller index 0 once per `Update()`. Face buttons are mapped by their
physical position (A/Cross = down, B/Circle = right, X/Square = left, Y/Triangle =
top), alongside the D-pad and shoulder buttons. `ApplyVibrationEffect` applies the
same 0-65535 motor value to both XInput motors.

### Design choice

The platform backend is selected at compile time (`PLATFORM_WINDOWS` or
`PLATFORM_PROSPERO`), while the button snapshot and action-query logic is shared.
This keeps native SDK headers out of the public API and avoids a runtime factory
and virtual backend when each build targets only one platform. A runtime-polymorphic
backend would be preferable if the application needed to switch devices/platform
implementations in one process; duplicated complete implementations would make
button/action behavior harder to keep consistent.

`Update()` stores the preceding and current button masks. This makes hold, pressed,
and released queries stable for all queries in the same frame. A regular disconnect
is treated as an empty state, so held buttons stop reporting hold and can report a
release for that frame. Unexpected XInput errors are printed to `stderr`; vibration
is skipped while disconnected, and values are clamped to the native 16-bit motor
range.

### PS5 / DualSense implementation

The `PLATFORM_PROSPERO` implementation initializes UserService, obtains the initial
user, initializes libpad, and opens the active user's standard controller. `Update()`
reads `ScePadData` and maps Triangle/Cross/Square/Circle, the D-pad, and L1/R1 into
the shared button mask. SDK failures are printed to `stderr`. `ApplyVibrationEffect()`
clamps the requested value to 0-255 and writes the same value to both DualSense motors
through `scePadSetVibration()`. Destruction closes the pad and terminates UserService.

## Terminal demos

When the program starts, choose `1` for the save-game controller test, `2` for
the input handling test, or `0` to quit. Press B/Circle in either controller
test to return to the menu. The input handling test reports button press and
release events and lists currently held buttons; hold A/Cross to test vibration.

## Save system

The shared save API is declared in `src/save/SaveSystemAPI.h` and implemented for
Windows in `src/save/SaveSystem.cpp`. Call `Initialize()` before using it and
`Shutdown()` when finished. Save names are restricted to ASCII letters, digits,
`_`, and `-` (up to 64 characters); files are stored under
`%LOCALAPPDATA%\CourseDevProject\Saves`.

`Save()` accepts a non-owning byte buffer. The Windows backend writes a versioned
header and checksum to a new temporary file, flushes it, and only then promotes it
to the primary save. The previous verified primary becomes `.bak`. Loads validate
the header, size, and checksum; if the primary is missing, unreadable, or corrupt,
the backend loads the backup and attempts to restore the primary. A missing save
returns an invalid `SaveFile`; call `SaveSystem::Free()` for every valid buffer
returned by `Load()`.

### PS5 backend preparation

`PLATFORM_PROSPERO` is deliberately not implemented by the Windows backend. The
console implementation must use the installed Prospero SDK's save-data mount,
save/load, and backup/rollback APIs; the Windows temporary-file strategy must not
be substituted for the native save feature. The backend should follow this
platform-neutral flow (SDK type and function names vary with SDK version):

```cpp
// Initialize: initialize the required user/save-data services and check each result.
// Save:
//   1. Mount the active user's save-data slot with the SDK save-data API.
//   2. Use the SDK save-data backup/rollback operation to protect the last good save.
//   3. Write the supplied bytes with the native save-data save operation.
//   4. Unmount, checking the result on every path.
// Load:
//   1. Mount and load the slot into a bounded buffer.
//   2. If loading/validation fails, use the SDK backup/rollback restore operation.
//   3. Retry the load, then unmount and return the loaded bytes.
```

Keep the SDK adapter in the `PLATFORM_PROSPERO` branch of `SaveSystem.cpp` (or a
separate platform-specific source selected by Premake). Confirm exact SDK names,
structures, mount flags, buffer sizing, and rollback semantics against the
installed PS5 SDK before enabling that build. Every SDK error must be reported;
an absent or unrecoverable save should return an invalid `SaveFile`, not crash.

### PS5 save-data implementation

The `PLATFORM_PROSPERO` backend initializes UserService and SaveData, obtains the
initial PS5 user, creates a save-data transaction resource, and uses
`sceSaveDataMount3()` to mount a hashed save-directory name for each public save
name. Saving prepares a transaction, writes one native save file, commits the
transaction, and commits or cancels the mount update. Loading mounts the same
directory read-only and copies a bounded file into the owned `SaveFile` buffer.
Missing or invalid saves return an invalid `SaveFile`, and SDK errors are logged.
