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

# Package the ordered SQLite scripts in RSC.Database, independent of the working directory.
function(embed_sqlite_updates schema connection)
  set(folder "${PROJECT_SOURCE_DIR}/sql/updates/${schema}/sqlite")
  file(GLOB scripts CONFIGURE_DEPENDS "${folder}/*.sql")
  list(SORT scripts COMPARE NATURAL)
  list(LENGTH scripts count)
  set(entries "")
  set(version 1)
  foreach(script IN LISTS scripts)
    get_filename_component(name "${script}" NAME)
    math(EXPR version "${version} + 1")
    if(NOT name MATCHES "^0*${version}_[a-z0-9_]+[.]sql$")
      message(FATAL_ERROR "Expected SQLite migration ${version} for ${schema}, found ${name}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${script}")
    file(READ "${script}" sql)
    string(APPEND entries "        {\"${name}\", R\"rsc_sql(${sql})rsc_sql\"},\n")
  endforeach()
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${schema}_updates.inc"
    CONTENT [=[
std::span<SQLiteUpdate const> @connection@DatabaseConnection::GetUpdates() const
{
    static constexpr std::array<SQLiteUpdate, @count@> Updates{{
@entries@    }};
    return Updates;
}
]=] @ONLY)
endfunction()

embed_sqlite_updates(auth Login)
embed_sqlite_updates(characters Character)
embed_sqlite_updates(world World)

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

# Generate precompiled header
if(USE_COREPCH)
  add_cxx_pch(database ${PRIVATE_PCH_HEADER})
endif()
