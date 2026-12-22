# Cross-compile the client extension only. Keep the server on the native toolchain.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86)
find_program(ZIG_EXECUTABLE zig
  HINTS "${CMAKE_CURRENT_LIST_DIR}/../../../build-wxl-tools/ziglang"
  REQUIRED)
find_program(CMAKE_RC_COMPILER llvm-rc
  HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin
  REQUIRED)
set(CMAKE_CXX_COMPILER "${ZIG_EXECUTABLE}" c++ -target x86-windows-gnu -nostdlib++)
