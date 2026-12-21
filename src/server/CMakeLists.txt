# This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
#
# This file is free software; as a special exception the author gives
# unlimited permission to copy and/or distribute it, with or without
# modifications, as long as this notice is preserved.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY, to the extent permitted by law; without even the
# implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

if(BUILD_SHARED_LIBS)
  message(FATAL_ERROR "RSC.Runtime requires statically linked game scripts. Use -DSCRIPTS=static -DWITH_DYNAMIC_LINKING=OFF.")
endif()

if(APPLE)
  set(RSC_LIBRARY_DIR Contents/Frameworks)
  set(RSC_RUNTIME_DIR Contents/MacOS)
  set(CMAKE_INSTALL_RPATH "@loader_path;@executable_path/../Frameworks")
elseif(WIN32)
  set(RSC_LIBRARY_DIR .)
  set(RSC_RUNTIME_DIR .)
else()
  set(RSC_LIBRARY_DIR lib)
  set(RSC_RUNTIME_DIR bin)
  set(CMAKE_INSTALL_RPATH "$ORIGIN;$ORIGIN/../lib")
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

add_subdirectory(database)
add_subdirectory(shared)
add_subdirectory(game)
add_subdirectory(authserver)
add_subdirectory(scripts)
add_subdirectory(worldserver)

add_subdirectory(runtime)
install(TARGETS database authserver worldserver
  LIBRARY DESTINATION ${RSC_LIBRARY_DIR}
  RUNTIME DESTINATION ${RSC_LIBRARY_DIR})
