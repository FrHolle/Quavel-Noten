cmake_minimum_required(VERSION 3.16)
project(quavel-noten VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets DBus)
find_package(Qt6 QUIET COMPONENTS Test)

add_library(noten STATIC
  src/sheetfinder.cpp src/sheetfinder.h
  src/playerclient.cpp src/playerclient.h
  src/pdfview.cpp src/pdfview.h
  src/window.cpp src/window.h
)
target_include_directories(noten PUBLIC src)
target_link_libraries(noten PUBLIC Qt6::Widgets Qt6::DBus)
target_compile_options(noten PRIVATE -Wall -Wextra)

add_executable(quavel-noten src/main.cpp)
target_link_libraries(quavel-noten PRIVATE noten)

if(Qt6Test_FOUND)
  enable_testing()
  add_executable(noten_test tests/noten_test.cpp)
  target_link_libraries(noten_test PRIVATE noten Qt6::Test)
  # Eigener D-Bus, damit der Test nie einen laufenden Player steuert.
  add_test(NAME noten_test COMMAND dbus-run-session -- $<TARGET_FILE:noten_test>)
  set_tests_properties(noten_test PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endif()
