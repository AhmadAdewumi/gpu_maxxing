cmake_minimum_required(VERSION 3.20)

project(vulkan_learning LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(glfw3 3.3 REQUIRED)
find_package(Vulkan REQUIRED)
find_package(glm CONFIG REQUIRED)

find_program(SLANGC_EXECUTABLE
    NAMES slangc
    HINTS "$ENV{HOME}/.local/bin"
    REQUIRED
)

# Shader source and output paths.
set(SHADER_SOURCE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/shader.slang"
)

set(SHADER_BINARY_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/shaders"
)

set(SHADER_SPV
    "${SHADER_BINARY_DIR}/shader.spv"
)

# Compile the Slang source into SPIR-V
add_custom_command(
    OUTPUT "${SHADER_SPV}"

    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${SHADER_BINARY_DIR}"

    COMMAND "${SLANGC_EXECUTABLE}"
        "${SHADER_SOURCE}"
        -target spirv
        -profile spirv_1_4
        -emit-spirv-directly
        -fvk-use-entrypoint-name
        -entry vertMain
        -entry fragMain
        -o "${SHADER_SPV}"

    DEPENDS "${SHADER_SOURCE}"

    COMMENT "Compiling Slang shader into SPIR-V"

    VERBATIM
)

# Target that builds the shader
add_custom_target(compile_shaders
    DEPENDS "${SHADER_SPV}"
)

add_executable(vulkan_learning src/main.cpp)

add_dependencies(vulkan_learning compile_shaders)

target_link_libraries(vulkan_learning
    PRIVATE
    glfw
    Vulkan::Vulkan
    glm::glm
)

target_include_directories(vulkan_learning PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
)

target_compile_definitions(vulkan_learning
    PRIVATE
        SHADER_SPV_PATH="${SHADER_SPV}"
)
