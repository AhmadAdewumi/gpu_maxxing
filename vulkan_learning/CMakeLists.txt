cmake_minimum_required(VERSION 3.20)

project(vulkan_learning LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(glfw3 3.3 REQUIRED)
find_package(Vulkan REQUIRED)

add_executable(vulkan_learning src/main.cpp)

target_link_libraries(vulkan_learning
    PRIVATE
    glfw
    Vulkan::Vulkan
)
