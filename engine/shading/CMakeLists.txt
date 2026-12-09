# The shader language (docs/shaders.md): its compiler and the shader machine
# on the processor. No dependencies but the core, so the project format,
# Studio, the renderers and the tools can all check and run shaders.
px_add_module(shading
    SOURCES
        src/Compiler.cpp
        src/Machine.cpp
    DEPS
        px::core)
# The machine must do each multiply and add as its own rounded step, as the
# GPU renderer's material shader does (its arithmetic is "precise"), so both
# renderers work out the same colours.
if(NOT MSVC)
    set_source_files_properties(src/Machine.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
else()
    set_source_files_properties(src/Machine.cpp PROPERTIES COMPILE_OPTIONS "/fp:precise")
endif()
