if(CONFIG_SPEECH_BACKEND_GRAVITY)
    set(backend "speech_gravity.cpp")
else()
    set(backend "speech_pico.c")
endif()

idf_component_register(
    SRCS "speech_text.cpp" ${backend}
    INCLUDE_DIRS "include" "../../boards"
    REQUIRES driver audio_i2s esp_timer
)

# speech_pico.c drives the engine directly: the component's own wrapper
# cannot interrupt an utterance and adds up to 0.5 s before each one.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_component_get_property(picotts_dir jmattsson__picotts COMPONENT_DIR)
    target_include_directories(${COMPONENT_LIB} PRIVATE "${picotts_dir}" "${picotts_dir}/pico/lib")

    # PicoTTS declares an array parameter with one dimension too many; GCC flags that at -O2.
    idf_component_get_property(picotts_lib jmattsson__picotts COMPONENT_LIB)
    target_compile_options(${picotts_lib} PRIVATE -Wno-stringop-overflow)
endif()
