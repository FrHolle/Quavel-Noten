cmake_minimum_required(VERSION 3.16)
project(quavel-noten VERSION 0.6.1 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

# Keine Pfade des Baurechners im fertigen Programm
add_compile_options(-ffile-prefix-map=${CMAKE_SOURCE_DIR}=. -ffile-prefix-map=${CMAKE_BINARY_DIR}=.)

# Adresse des Quelltexts für "Über", leer lässt die Zeile weg
set(SOURCE_URL "" CACHE STRING "Adresse des Quelltexts")

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets DBus Concurrent Network)
find_package(Qt6 QUIET COMPONENTS Test)
find_package(SQLite3 REQUIRED)

add_library(noten STATIC
  src/appicon.cpp src/appicon.h
  src/namematch.cpp src/namematch.h
  src/sheetfinder.cpp src/sheetfinder.h
  src/onlinedialog.cpp src/onlinedialog.h
  src/onlinesearch.cpp src/onlinesearch.h
  src/pageimage.cpp src/pageimage.h
  src/playerclient.cpp src/playerclient.h
  src/sheetnamer.cpp src/sheetnamer.h
  src/renamedialog.cpp src/renamedialog.h
  src/sheetview.cpp src/sheetview.h
  src/songlist.cpp src/songlist.h
  src/textpage.cpp src/textpage.h
  src/theme.cpp src/theme.h
  src/window.cpp src/window.h
)
qt_add_resources(noten appicon PREFIX /icons BASE packaging
  FILES packaging/quavel-noten.svg packaging/quavel-noten-klein.svg)
target_include_directories(noten PUBLIC src)
target_link_libraries(noten PUBLIC Qt6::Widgets Qt6::DBus Qt6::Concurrent Qt6::Network SQLite::SQLite3)
target_compile_definitions(noten PRIVATE SOURCE_URL="${SOURCE_URL}")
target_compile_options(noten PRIVATE -Wall -Wextra)

add_executable(quavel-noten src/main.cpp)
target_link_libraries(quavel-noten PRIVATE noten)
target_compile_definitions(quavel-noten PRIVATE VERSION="${PROJECT_VERSION}")

install(FILES COPYING DESTINATION share/doc/quavel-noten)
install(TARGETS quavel-noten RUNTIME DESTINATION bin)
install(FILES packaging/quavel-noten.desktop DESTINATION share/applications)
install(FILES packaging/quavel-noten.svg DESTINATION share/icons/hicolor/scalable/apps)
# Vereinfachte Fassung für kleine Größen
foreach(size 16 22 24 32)
  install(FILES packaging/quavel-noten-klein.svg DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME quavel-noten.svg)
endforeach()

if(Qt6Test_FOUND)
  enable_testing()
  foreach(test noten_test page_test theme_test rename_test online_test icon_test)
    add_executable(${test} tests/${test}.cpp)
    target_link_libraries(${test} PRIVATE noten Qt6::Test)
    # Eigener D-Bus, damit der Test nie einen laufenden Player steuert.
    add_test(NAME ${test} COMMAND dbus-run-session -- $<TARGET_FILE:${test}>)
    set_tests_properties(${test} PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen TIMEOUT 90)
  endforeach()
endif()
