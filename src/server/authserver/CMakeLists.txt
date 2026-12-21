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

CollectIncludeDirectories(
  ${CMAKE_CURRENT_SOURCE_DIR}
  PUBLIC_INCLUDES
  # Exclude
  ${CMAKE_CURRENT_SOURCE_DIR}/PrecompiledHeaders)

add_library(authserver SHARED ${PRIVATE_SOURCES})
target_link_libraries(authserver PRIVATE trinity-core-interface shared)
target_include_directories(authserver PRIVATE ${PUBLIC_INCLUDES} ${CMAKE_CURRENT_BINARY_DIR})
set_target_properties(authserver PROPERTIES
  PREFIX ""
  OUTPUT_NAME "RSC.Auth"
  DEFINE_SYMBOL RSC_AUTH_EXPORTS
  COMPILE_WARNING_AS_ERROR ${WITH_WARNINGS_AS_ERRORS}
  FOLDER "server")

if(USE_COREPCH)
  add_cxx_pch(authserver PrecompiledHeaders/authPCH.h)
endif()
