#!/bin/bash 

/bin/bash ./extern/vcpkg/bootstrap-vcpkg.sh

./extern/vcpkg/vcpkg integrate install

if [ -e "./extern/StarlightAppBuilder/init.sh" ]; then
    echo "StarlightAppBuilder Already Initialized"
else
    git submodule init
    git submodule update --recursive
fi

cd ./extern/StarlightAppBuilder
/bin/bash ./init.sh

cd ../../

mkdir build
mkdir build/Debug

cd build/Debug

# 'windowed' installs the glfw3/imgui deps that HEADLESS=OFF (the default)
# needs; quote it so the shell keeps the ';' as one argument.
cmake -DCMAKE_TOOLCHAIN_FILE="../../extern/vcpkg/scripts/buildsystems/vcpkg.cmake" -DCMAKE_BUILD_TYPE=Debug -DBUILD_UNIT_TESTS=ON -DVCPKG_MANIFEST_FEATURES="windowed;tests" ../../

cmake --build . --config Debug