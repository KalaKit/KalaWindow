# 1.8.0

- fixed issue where Zenity can parse popup messages as markdown on Linux
- eliminated unnecessary std::system checks in x11 global window init startup
- removed unused windows_gnu notification systems
- removed startup menu system for notifications, replaced with registry based setup
- removed KW_NO_SHORTCUT because the registry now always registers the app if it already hasn't done so

# 1.7.0

- replaced windows.h with forward declarations in message loop header
- moved ClearInputEvents to private in input header
- made input, per window vulkan context destroy functions private
- added GetDraggingMouseButtons to input api
- fixed GetFiles FileType::FILE_CUSTOM extension cleanup logic
- demoted some errors to warnings
- simplified message loop input callbacks to getters
- simplified build and dependency system
- display file, function, line and column if program force close is called
- added canCloseCallback to prevent per-window shutdown if app developer wants to keep app active
- fixed createpopup issues for createpopup on x11 and added correct handling for yes-no-cancelPopupResult

# 1.6.0

- added missing private update function for x11 message loop header
- added ismaximized getter
- added bool requirement to resize callback setter, true means force rebuild
- cleaned up x11 fullscreen, maximized and visible logic
- fixed x11 broken resize callback logic

# 1.5.0

- crash log layout cleanup
- cleaned up hex-dec inconsistencies in crash handler logic
- cleaned up warnings
- added missing fixed underlying types to enums
- added missing unknown exception code/signal for windows and linux
- added nodiscard where applicable
- added additional error logging
- registry overhaul
- fixed inconsistent resize callback on windows and linux
- fixed incorrect Windows version and virtual machine detection on both Windows and Linux
- added KW_USE_GPU_AV definition for advanced Vulkan debugging, only useful in debug mode when validation is already internally enabled

# 1.4.0

- no longer need to manually initialize global vulkan
- moved crash init to internal window_global init
- can set app name and extentions with separate functions
- exposed getters for detecting if on Wine or virtual machine
- added vulkan version setter
- displaying virtual machine status in os info
- added windows build version and revision getters

# 1.3.0

- added cpu, gpu, ram and os system info to crash handler log
- fixed windows popup message order
- no longer need to manually initialize crash handler

# 1.2.4

- fixed GetFiles not cleaning up held key data after file explorer UI is closed
- added cpu, gpu, ram and os system info getters

# 1.2.3

- flipped incorrect SetForceCloseContent target and reason order
- using CreatePopup in linux crash handler like in windows crash handler

# 1.2.2

- Made unsafe to call destructors private in `graphics/window.hpp`, `graphics/vulkan.hpp` and `core/input.hpp`

# 1.2.1

- Fixed libcanberra and libnotify never being set true on x11

# 1.2.0

- Removed dpi selection at window creation, Windows is locked to 'DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2'
- Privated some potentially dangerous input header functions
- Fixed some raw input issues on windows and linux
- Flipped incorrect popup title and message order
- Fixed notifications not appearing on windows (requires startup app shortcut creation, can be disabled with KW_NO_SHORTCUT)
- Fixed linux not showing call stack at crash, fixed linux not creating dump at crash

# 1.1.0

- Simplified initialization and update logic

# 1.0.0

- None. This is the first release of KalaWindow in its stable state for Windows and Linux.
