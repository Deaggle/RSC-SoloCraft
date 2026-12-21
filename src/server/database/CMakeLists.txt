# This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
#
# This file is free software; as a special exception the author gives
# unlimited permission to copy and/or distribute it, with or without
# modifications, as long as this notice is preserved.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY, to the extent permitted by law; without even the
# implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

CollectSourceFiles(
  ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE_SOURCES
  # Exclude
  ${CMAKE_CURRENT_SOURCE_DIR}/PrecompiledHeaders)

if(USE_COREPCH)
  set(PRIVATE_PCH_HEADER PrecompiledHeaders/databasePCH.h)
endif()

GroupSources(${CMAKE_CURRENT_SOURCE_DIR})

if(APPLE AND HOMEBREW_PREFIX AND NOT SQLite3_ROOT)
  set(SQLite3_ROOT "${HOMEBREW_PREFIX}/opt/sqlite")
endif()
set(CMAKE_FIND_LIBRARY_SUFFIXES "${CMAKE_STATIC_LIBRARY_SUFFIX}")
find_package(SQLite3 3.37 REQUIRED)
if(NOT TARGET SQLite3::SQLite3)
  add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
endif()
if(NOT WIN32 AND NOT SQLite3_LIBRARY MATCHES "\\.a$")
  message(FATAL_ERROR "RSC.Database requires a static SQLite3 archive")
endif()

add_library(database SHARED ${PRIVATE_SOURCES})
set_target_properties(database PROPERTIES PREFIX "" OUTPUT_NAME "RSC.Database")
if(NOT BUILD_SHARED_LIBS)
  target_compile_definitions(database PUBLIC RSC_DATABASE_SHARED)
  target_compile_definitions(common PRIVATE RSC_DATABASE_SHARED)
endif()
if(APPLE)
  target_link_options(database PRIVATE "LINKER:-unexported_symbol,_sqlite3*")
endif()
add_executable(rsc-check-auth EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/Tools/Migration/CheckAuth.cpp")
target_link_libraries(rsc-check-auth PRIVATE database)

CollectIncludeDirectories(
  ${CMAKE_CURRENT_SOURCE_DIR}
  PUBLIC_INCLUDES
  # Exclude
  ${CMAKE_CURRENT_SOURCE_DIR}/PrecompiledHeaders)

target_include_directories(database
  PUBLIC
    ${PUBLIC_INCLUDES}
  PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR})

target_link_libraries(database
  PRIVATE
    trinity-core-interface
    SQLite3::SQLite3 ${CMAKE_DL_LIBS}
  PUBLIC
    common)

set_target_properties(database
  PROPERTIES
    COMPILE_WARNING_AS_ERROR ${WITH_WARNINGS_AS_ERRORS}
    DEFINE_SYMBOL TRINITY_API_EXPORT_DATABASE
    FOLDER "server")

if(UNIX)
  install(TARGETS database LIBRARY DESTINATION lib)
elseif(WIN32)
  install(TARGETS database RUNTIME DESTINATION "${CMAKE_INSTALL_PREFIX}")
endif()

# Generate precompiled header
if(USE_COREPCH)
  add_cxx_pch(database ${PRIVATE_PCH_HEADER})
endif()
