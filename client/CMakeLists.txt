add_executable(access_client WIN32
    main.cpp
    mainwindow.cpp
    mainwindow.h
)

target_link_libraries(access_client PRIVATE
    access_client_support
    Qt6::Widgets
    Qt6::Multimedia
    Qt6::MultimediaWidgets
    Qt6::Concurrent
)

if(EXISTS "${PROJECT_SOURCE_DIR}/models")
    add_custom_command(TARGET access_client POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${PROJECT_SOURCE_DIR}/models" "$<TARGET_FILE_DIR:access_client>/models"
        VERBATIM
    )
endif()

if(WIN32 AND TARGET opencv_world)
    get_target_property(opencv_world_type opencv_world TYPE)
endif()
if(opencv_world_type STREQUAL "SHARED_LIBRARY")
    add_custom_command(TARGET access_client POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:opencv_world>" "$<TARGET_FILE_DIR:access_client>"
        VERBATIM
    )
endif()
