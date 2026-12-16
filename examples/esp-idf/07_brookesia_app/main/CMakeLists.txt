# 你的原有内容
file(GLOB_RECURSE MAIN_SRCS ./*.cpp ./*.c)
set(EMBEDDED_FILES "")

if (CONFIG_EXAMPLE_COZE_AGENT_PRIVATE_KEY_FILE_PATH)
    list(APPEND EMBEDDED_FILES ${CONFIG_EXAMPLE_COZE_AGENT_PRIVATE_KEY_FILE_PATH})
    message(STATUS "Coze Private Key Path: ${CONFIG_EXAMPLE_COZE_AGENT_PRIVATE_KEY_FILE_PATH}")
endif()

idf_component_register(
    SRCS ${MAIN_SRCS}
    INCLUDE_DIRS "."
    EMBED_TXTFILES ${EMBEDDED_FILES}
)

target_compile_options(${COMPONENT_LIB} PUBLIC -Wno-missing-field-initializers)

# 说明：原先这里用 get_component_library("gmf_core") + target_compile_options 给
# espressif__gmf_core 追加 -fpermissive，该写法本身不成立：
#   1) main 组件比所有 managed_components 先被 add_subdirectory，此处
#      目标 __idf_espressif__gmf_core 尚未创建，CMake 会报
#      "Cannot specify compile options for target ... which is not built by this project"；
#   2) gmf_core 0.6.1 只有 C 源文件（46 个 .c，0 个 C++），-fpermissive 是 C++ 选项，
#      对它没有任何作用（而且 IDF 默认 -Werror，即便降级成警告也仍会报错）。
# 若确实要给某个组件追加编译选项，应改在该组件自己的 CMakeLists.txt 中、
# 完成 idf_component_register / register_component 之后再对 ${COMPONENT_LIB} 调用。
