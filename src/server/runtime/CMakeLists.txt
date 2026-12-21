add_executable(RSC.Runtime Main.cpp Services.h)
target_link_libraries(RSC.Runtime PRIVATE trinity-core-interface shared authserver worldserver)
set_target_properties(RSC.Runtime PROPERTIES FOLDER "server")
install(TARGETS RSC.Runtime RUNTIME DESTINATION ${RSC_RUNTIME_DIR})

if(COPY_CONF)
  add_custom_command(TARGET RSC.Runtime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/RSC.Runtime.conf.dist" "$<TARGET_FILE_DIR:RSC.Runtime>")
  install(FILES RSC.Runtime.conf.dist DESTINATION ${RSC_RUNTIME_DIR})
endif()
