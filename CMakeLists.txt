cmake_minimum_required(VERSION 3.21)

project(
    HearthfireUnlimitedAdoptions
    VERSION 1.2.0
    DESCRIPTION "Unlimited Hearthfire adoptions."
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(SKYRIM)

# CommonLibSSE-NG (alandtse/CommonLibVR), from the shared checkout.
set(COMMONLIB_DIR "D:/Development/CommonLibSSE-NG" CACHE PATH "CommonLibSSE-NG source")
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMONLIB_DIR}" CommonLibSSE EXCLUDE_FROM_ALL)

add_library(${PROJECT_NAME} SHARED src/main.cpp src/Dialogue.cpp src/Homes.cpp src/Children.cpp src/Strings.cpp src/Menu.cpp)
target_include_directories(${PROJECT_NAME} PRIVATE src extern/SKSEMenuFramework)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_options(${PROJECT_NAME} PRIVATE /Zc:preprocessor)
target_link_libraries(${PROJECT_NAME} PRIVATE CommonLibSSE::CommonLibSSE)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)

set(OUTPUT_FOLDER "C:/Steam/steamapps/common/Skyrim Special Edition/ModOrganizer Data/mods/Hearthfire Unlimited Adoptions"
    CACHE PATH "Mod folder to deploy the built DLL/PDB into")
set(DLL_FOLDER "${OUTPUT_FOLDER}/SKSE/Plugins")
add_custom_command(
    TARGET ${PROJECT_NAME}
    POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${DLL_FOLDER}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${DLL_FOLDER}/$<TARGET_FILE_NAME:${PROJECT_NAME}>"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_PDB_FILE:${PROJECT_NAME}>" "${DLL_FOLDER}/$<TARGET_PDB_FILE_NAME:${PROJECT_NAME}>"
    VERBATIM)
