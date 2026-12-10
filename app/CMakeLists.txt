juce_add_gui_app (F13LD_S4MPL3R
    PRODUCT_NAME            "F13LD S4MPL3R"
    COMPANY_NAME            "F13LD"
    BUNDLE_ID               com.f13ld.s4mpl3r
    VERSION                 ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "F13LD S4MPL3R records live input into its sample pool.")

target_sources (F13LD_S4MPL3R PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/FieldView.cpp
    Source/TapeDeck.cpp
    Source/SampleShelf.cpp
    Source/Session.cpp
    Source/SnapshotBar.cpp
    Source/MainSession.cpp
    Source/MainMidi.cpp
    Source/MidiSync.cpp
    Source/LinkSync.cpp)

target_compile_definitions (F13LD_S4MPL3R PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:F13LD_S4MPL3R,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:F13LD_S4MPL3R,JUCE_VERSION>")

if (F13LD_WITH_LINK)
    target_link_libraries (F13LD_S4MPL3R PRIVATE Ableton::Link)
    target_compile_definitions (F13LD_S4MPL3R PRIVATE F13LD_HAS_LINK=1)
endif()

target_link_libraries (F13LD_S4MPL3R
    PRIVATE
        f13ld_engine
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
