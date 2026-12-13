SETLOCAL

git submodule init 
git submodule update

REM Get script path
SET mypath=%~dp0
SET wpath=%mypath:~0,-1%
SET appBuilderDir=%wpath%\extern\StarlightAppBuilder

REM Ensure build directory exists
if not exist "%wpath%\build" mkdir "%wpath%\build"
if not exist "%wpath%\build\Debug" mkdir "%wpath%\build\Debug"

REM Bootstrap vcpkg
call "%wpath%\extern\vcpkg\bootstrap-vcpkg.bat"

REM Integrate vcpkg
"%wpath%\extern\vcpkg\vcpkg.exe" integrate install

REM Go to build directory
cd /d "%wpath%\build"

REM Check if AppBuilder is initialized
if exist "%appBuilderDir%" (
    echo StarlightAppBuilder Already Initialized
) else (
    echo Initializing StarlightAppBuilder Project && cd /d "%appBuilderDir%" && call "%appBuilderDir%\init.bat"
)

REM Configure and build with CMake's default generator (Visual Studio).
REM CMakeLists.txt enables /MP for the Visual Studio generator (mapped to the
REM vcxproj MultiProcessorCompilation element); windowed installs the
REM glfw3/imgui deps that HEADLESS=OFF (the default) needs.
cd /d "%wpath%\build\Debug"
cmake -DCMAKE_TOOLCHAIN_FILE="%wpath%\extern\vcpkg\scripts\buildsystems\vcpkg.cmake" -DCMAKE_BUILD_TYPE=Debug -DBUILD_UNIT_TESTS=ON "-DVCPKG_MANIFEST_FEATURES=windowed;tests" ../../
cmake --build . --config Debug

ENDLOCAL
