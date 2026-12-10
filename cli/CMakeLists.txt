# wysette-cli: a Sphinx project's PDF from the command line, as Wysette makes it.
# C++17, with Qt 6 or Qt 5.15 (Core only); Qt 6 is used when both are found.
#
#   cmake -S cli -B cli/build -DCMAKE_PREFIX_PATH=~/Qt/6.11.2/gcc_64
#   cmake --build cli/build
#
# assets/ comes from the app's layout code: npx tsx scripts/cli-assets.ts.
cmake_minimum_required(VERSION 3.16)
project(wysette-cli LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core)
find_package(Qt${QT_VERSION_MAJOR} 5.15 REQUIRED COMPONENTS Core)

include(FetchContent)
FetchContent_Declare(tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(tomlplusplus)

add_executable(wysette-cli
  src/main.cpp
  src/Assets.cpp
  src/Chrome.cpp
  src/Common.cpp
  src/Options.cpp
  src/PdfExport.cpp
  src/PdfOutline.cpp
  src/Project.cpp
  src/Settings.cpp
  src/SphinxBuild.cpp
  resources.qrc)

target_link_libraries(wysette-cli PRIVATE Qt${QT_VERSION_MAJOR}::Core tomlplusplus::tomlplusplus)
target_compile_options(wysette-cli PRIVATE -Wall -Wextra)
