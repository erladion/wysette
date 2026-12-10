# wysette-cli: a Sphinx project's PDF from the command line, as Wysette makes it.
#
#   cmake -S cli -B cli/build -DCMAKE_PREFIX_PATH=~/Qt/6.11.2/gcc_64
#   cmake --build cli/build
#
# assets/ comes from the app's layout code: npx tsx scripts/cli-assets.ts.
cmake_minimum_required(VERSION 3.21)
project(wysette-cli LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core)
qt_standard_project_setup()

include(FetchContent)
FetchContent_Declare(tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(tomlplusplus)

qt_add_executable(wysette-cli
  src/main.cpp
  src/Assets.cpp
  src/Chrome.cpp
  src/Common.cpp
  src/Options.cpp
  src/PdfExport.cpp
  src/PdfOutline.cpp
  src/Project.cpp
  src/Settings.cpp
  src/SphinxBuild.cpp)

qt_add_resources(wysette-cli "assets"
  PREFIX "/assets"
  BASE assets
  FILES assets/layout.js assets/print.css assets/constants.json)
qt_add_resources(wysette-cli "sphinx"
  PREFIX "/sphinx"
  BASE ../resources/sphinx
  FILES ../resources/sphinx/mysteditor_build.py)

target_link_libraries(wysette-cli PRIVATE Qt6::Core tomlplusplus::tomlplusplus)
target_compile_options(wysette-cli PRIVATE -Wall -Wextra)
