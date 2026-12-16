idf_component_register(
    SRCS "Drawpanel.cpp" "assets/img_app_drawpanel.c"
    INCLUDE_DIRS "."
    REQUIRES brookesia_core)

set_source_files_properties(
    "Drawpanel.cpp"
    PROPERTIES
        COMPILE_FLAGS "-Wno-missing-field-initializers"
)
