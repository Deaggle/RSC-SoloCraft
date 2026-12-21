# This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
#
# This file is free software; as a special exception the author gives
# unlimited permission to copy and/or distribute it, with or without
# modifications, as long as this notice is preserved.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY, to the extent permitted by law; without even the
# implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

set(PRIVATE_SOURCES WorldService.cpp)

add_library(worldserver SHARED ${PRIVATE_SOURCES})
target_link_libraries(worldserver PRIVATE trinity-core-interface scripts game)
target_include_directories(worldserver PRIVATE ${PUBLIC_INCLUDES} ${CMAKE_CURRENT_BINARY_DIR})
set_target_properties(worldserver PROPERTIES
  PREFIX ""
  OUTPUT_NAME "RSC.World"
  DEFINE_SYMBOL RSC_WORLD_EXPORTS
  COMPILE_WARNING_AS_ERROR ${WITH_WARNINGS_AS_ERRORS}
  FOLDER "server")

if(USE_COREPCH)
  add_cxx_pch(worldserver PrecompiledHeaders/worldPCH.h)
endif()
