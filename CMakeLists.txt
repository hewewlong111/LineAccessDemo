cmake_minimum_required(VERSION 3.24)
project(LineAccess VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(MSVC)
    add_compile_options(/utf-8)
endif()

option(LINE_ACCESS_BUILD_CLIENT "Build the Qt Widgets terminal" ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network Sql)

add_library(access_wire STATIC common/protocol.cpp common/protocol.h)
target_include_directories(access_wire PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)
target_link_libraries(access_wire PUBLIC Qt6::Core)

add_subdirectory(server)

if(LINE_ACCESS_BUILD_CLIENT)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Multimedia MultimediaWidgets Concurrent)
    set(bundled_opencv "${CMAKE_CURRENT_SOURCE_DIR}/third_party/opencv/build")
    if(MSVC AND NOT OpenCV_DIR AND EXISTS "${bundled_opencv}/OpenCVConfig.cmake")
        set(OpenCV_DIR "${bundled_opencv}")
    endif()
    find_package(OpenCV 4.10 REQUIRED COMPONENTS core imgproc dnn objdetect)

    add_library(access_client_support STATIC
        client_support/accessconnection.cpp client_support/accessconnection.h
        client_support/faceextractor.cpp client_support/faceextractor.h)
    target_include_directories(access_client_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/client_support)
    target_include_directories(access_client_support PRIVATE ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(access_client_support
        PUBLIC access_wire Qt6::Network Qt6::Gui
        PRIVATE ${OpenCV_LIBS})

    add_subdirectory(client)
endif()
