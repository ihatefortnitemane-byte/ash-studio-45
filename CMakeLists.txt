cmake_minimum_required(VERSION 3.22)
# ---- macOS: um unico binario universal --------------------------------------
# Intel antigo (High Sierra 10.13+) e Apple Silicon (M1+) no mesmo .app.
# JUCE 8 suporta deployment target a partir de 10.11, entao 10.13 e seguro.
# Precisa estar ANTES de project(): o CMake le essas variaveis ao habilitar
# as linguagens. (O workflow de CI passa os mesmos valores via -D.)
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS minimo suportado (High Sierra)")
  set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "Arquiteturas do binario universal")
endif()
project(ASH45Native VERSION 0.3.38 LANGUAGES C CXX)
# Nao empacotar os arquivos de desenvolvimento do JUCE/SoundTouch: as regras
# de install() deles nao tem COMPONENT, entao cairiam no componente
# "Unspecified" — que o CPack SEMPRE instala (ele forca
# CPACK_COMPONENT_UNSPECIFIED_REQUIRED=TRUE). A solucao e dar a elas um
# componente proprio ("dev"): so o componente "app" vai para os pacotes
# (ver CPACK_COMPONENTS_ALL la embaixo). As regras de install do app usam
# COMPONENT app explicitamente, entao nao sao afetadas.
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME "dev")
if(MSVC)
  # Runtime estatico (/MT): o .exe final nao precisa do Visual C++ Redistributable
  # instalado na maquina do usuario. JUCE suporta /MT e tudo aqui e compilado
  # do fonte, entao nao ha DLL pre-compilada exigindo o runtime dinamico.
  # (Se algum dia der problema no Windows, apague este bloco: o build volta
  # para /MD e ai o usuario final precisa instalar o vcredist.)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(ASH_CORE_ONLY "Build dependency-free DSP tests only" OFF)

# ---- SoundTouch (motor de pitch do A$H Tune 45) ------------------------------
# Biblioteca LGPL-2.1. Mantenha a licenca/avisos ao distribuir a DAW.
include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(SOUNDSTRETCH OFF CACHE BOOL "" FORCE)
set(SOUNDTOUCH_DLL OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(INTEGER_SAMPLES OFF CACHE BOOL "" FORCE)
# DOWNLOAD_EXTRACT_TIMESTAMP existe so a partir do CMake 3.24; sem ele o
# FetchContent funciona igual (so o timestamp do arquivo extraido muda).
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
  set(_ash_fetch_timestamp DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
else()
  set(_ash_fetch_timestamp "")
endif()
# O tarball oficial vem de surina.net (hash MD5 verificado). Esse servidor
# falha com frequencia (testado em 2026-12-05: HEAD ok, GET vazio) — se o
# download falhar, o configure cai para o espelho Codeberg (mesmo tag 2.3.2;
# fontes verificadas identicas ao tarball oficial, so o empacotamento difere,
# por isso sem hash no espelho). A ordem e sempre: surina primeiro, espelho
# so se o oficial falhar. O build do Windows nao muda no caso normal.
set(SOUNDITCH_URL "https://www.surina.net/soundtouch/soundtouch-2.3.2.tar.gz" CACHE STRING "URL do tarball oficial do SoundTouch 2.3.2")
set(SOUNDITCH_MIRROR_URL "https://codeberg.org/soundtouch/soundtouch/archive/2.3.2.tar.gz" CACHE STRING "Espelho do SoundTouch 2.3.2, usado se o oficial falhar")
# Sonda o oficial primeiro (com hash); se falhar, usa o espelho. O probe
# roda a cada configure, mas o FetchContent so baixa de novo se a URL
# declarada mudar — reconfigurar o mesmo build dir nao baixa nada duas vezes.
set(_soundtouch_probe "${CMAKE_BINARY_DIR}/soundtouch-2.3.2.tar.gz")
# Sem EXPECTED_HASH aqui: com hash, um download falho vira erro fatal do
# CMake e aborta o configure antes do fallback. O hash e verificado a mao
# logo abaixo com file(MD5).
file(DOWNLOAD "${SOUNDITCH_URL}" "${_soundtouch_probe}"
     STATUS _soundtouch_status TIMEOUT 180)
list(GET _soundtouch_status 0 _soundtouch_code)
if(_soundtouch_code EQUAL 0)
  file(MD5 "${_soundtouch_probe}" _soundtouch_md5)
  if(NOT _soundtouch_md5 STREQUAL "058db201df6151e3cbd07dc8929885c4")
    set(_soundtouch_code 1)
    set(_soundtouch_status "hash MD5 divergente: ${_soundtouch_md5}")
  endif()
endif()
if(_soundtouch_code EQUAL 0)
  FetchContent_Declare(SoundTouch
    URL "file://${_soundtouch_probe}"
    URL_HASH MD5=058db201df6151e3cbd07dc8929885c4
    ${_ash_fetch_timestamp})
else()
  message(STATUS "SoundTouch: ${SOUNDITCH_URL} indisponivel (${_soundtouch_status}); usando o espelho ${SOUNDITCH_MIRROR_URL}")
  FetchContent_Declare(SoundTouch
    URL "${SOUNDITCH_MIRROR_URL}"
    ${_ash_fetch_timestamp})
endif()
FetchContent_MakeAvailable(SoundTouch)
target_compile_definitions(SoundTouch PUBLIC SOUNDTOUCH_FLOAT_SAMPLES SOUNDTOUCH_PREVENT_CLICK_AT_RATE_CROSSOVER)

# ---- Shine (built-in MP3 encoder, replaces the ffmpeg dependency) -----------
# Biblioteca LGPL-2.1 (mesma familia do SoundTouch). Mantenha a licenca/avisos
# ao distribuir a DAW. Shine has no CMakeLists.txt, so FetchContent only
# downloads it (Populate) and the static library is built from its sources
# below. 44.1 kHz stereo at 320 kbps CBR was verified on Linux (ffprobe
# decodes the output); the AVX2/NEON kernel files have scalar fallbacks, so
# the same sources compile on MSVC.
# O download e por tarball (codeload) do mesmo commit que o antigo GIT_TAG —
# o `git clone` travava atras de alguns proxies, o tarball via HTTPS nao.
FetchContent_Declare(Shine
  URL https://codeload.github.com/toots/shine/tar.gz/1fbbe00843feece1166cc06b6599b91c5401edfa
  ${_ash_fetch_timestamp})
FetchContent_GetProperties(Shine)
if(NOT shine_POPULATED)
  FetchContent_Populate(Shine)
endif()
add_library(Shine STATIC
  ${shine_SOURCE_DIR}/src/lib/bitstream.c
  ${shine_SOURCE_DIR}/src/lib/huffman.c
  ${shine_SOURCE_DIR}/src/lib/info.c
  ${shine_SOURCE_DIR}/src/lib/kernels.c
  ${shine_SOURCE_DIR}/src/lib/kernels_arm.c
  ${shine_SOURCE_DIR}/src/lib/kernels_x86.c
  ${shine_SOURCE_DIR}/src/lib/l3bitstream.c
  ${shine_SOURCE_DIR}/src/lib/l3loop.c
  ${shine_SOURCE_DIR}/src/lib/l3mdct.c
  ${shine_SOURCE_DIR}/src/lib/l3subband.c
  ${shine_SOURCE_DIR}/src/lib/layer3.c
  ${shine_SOURCE_DIR}/src/lib/precomputed_tables.c
  ${shine_SOURCE_DIR}/src/lib/psy.c
  ${shine_SOURCE_DIR}/src/lib/resample.c
  ${shine_SOURCE_DIR}/src/lib/reservoir.c
  ${shine_SOURCE_DIR}/src/lib/tables.c)
target_include_directories(Shine PUBLIC ${shine_SOURCE_DIR}/src/lib)
set_target_properties(Shine PROPERTIES C_STANDARD 99)
if(UNIX)
  target_link_libraries(Shine PRIVATE m)
endif()

# ---- Engine tests (no JUCE needed) -------------------------------------------
find_package(Threads REQUIRED)
enable_testing()
set(ASH45_TESTS core extended selection workflow bus_slots expanded presets variants
    recording hosting instrument_integration pitch_artifacts insert_reorder realtime pianoview time_stretch midi fx_individual sampler_envelope transport_pause send_render realtime_queue cow_audio pitch_rates render_stats tune45_latency pdc project_format drum_rack export_midi rack_split piano_slide mp3_encode knob_arc live_lock_miss live_export_level export_deterministic multiband)
foreach(name IN LISTS ASH45_TESTS)
  add_executable(ash_${name}_test tests/${name}.cpp)
  target_include_directories(ash_${name}_test PRIVATE src ${shine_SOURCE_DIR}/src/lib)
  target_link_libraries(ash_${name}_test PRIVATE Threads::Threads SoundTouch Shine)
  # The regression tests intentionally rely on assert(), also in Release builds.
  if(MSVC)
    target_compile_options(ash_${name}_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(ash_${name}_test PRIVATE -UNDEBUG)
  endif()
  add_test(NAME native_${name} COMMAND ash_${name}_test)
endforeach()
if(ASH_CORE_ONLY)
  return()
endif()

# ---- JUCE ---------------------------------------------------------------------
set(JUCE_DIR "" CACHE PATH "Path to JUCE source checkout")
if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
  add_subdirectory("${JUCE_DIR}" JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

# ---- Application --------------------------------------------------------------
juce_add_gui_app(ASH45 PRODUCT_NAME "ASH Studio 45 Native" COMPANY_NAME "ASH Studio 45"
  BUNDLE_ID com.ashstudio45.ash45)
target_sources(ASH45 PRIVATE src/Main.cpp)
if(MSVC)
  target_compile_options(ASH45 PRIVATE /utf-8)   # source files are UTF-8; avoids garbled text on Windows
endif()
target_compile_definitions(ASH45 PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1)
# Audio Units are macOS-only (JUCE_PLUGINHOST_AU defaults to 0 in JUCE 8).
# With this defined, addDefaultFormats() registers AudioUnitPluginFormat
# and the scanner enumerates AUs from the system component registry.
if(APPLE)
  target_compile_definitions(ASH45 PRIVATE JUCE_PLUGINHOST_AU=1)
  # JUCE's juce_audio_processors module does not link AudioUnit itself
  # (its OSXFrameworks are only CoreAudio/CoreMIDI/AudioToolbox), so AU
  # hosting needs the framework explicitly — both for osxcross and Xcode.
  target_link_libraries(ASH45 PRIVATE "-framework AudioUnit")
endif()
if(UNIX AND NOT APPLE)
  target_compile_definitions(ASH45 PRIVATE JUCE_JACK=1 JUCE_ALSA=1)
endif()
target_link_libraries(ASH45 PRIVATE SoundTouch Shine juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Optional legacy VST2 hosting (requires a legally obtained SDK).
set(ASH_VST2_SDK "$ENV{ASH_VST2_SDK}" CACHE PATH "Optional legally obtained legacy VST2 SDK")
if(ASH_VST2_SDK)
  juce_set_vst2_sdk_path("${ASH_VST2_SDK}")
  target_link_libraries(ASH45 PRIVATE juce_vst2_sdk)
  target_compile_definitions(ASH45 PRIVATE JUCE_PLUGINHOST_VST=1)
endif()

# ---- Instalacao / empacotamento ---------------------------------------------
# `cmake --build build --target package` (ou `cpack` dentro de build/) gera:
#   Windows: ZIP com o .exe | macOS: .dmg com o .app | Linux: .tar.gz
# (No Linux, o formato recomendado para distribuir e o AppImage — ver
# tools/make-appimage.sh; o .tar.gz aqui e so um extra.)
# Volta o componente padrao ao normal (as regras abaixo usam COMPONENT app).
unset(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME)
install(TARGETS ASH45
  RUNTIME DESTINATION . COMPONENT app
  BUNDLE DESTINATION . COMPONENT app)
# Avisos LGPL do SoundTouch e do Shine: precisam acompanhar a distribuicao.
if(EXISTS "${soundtouch_SOURCE_DIR}/COPYING.TXT")
  install(FILES "${soundtouch_SOURCE_DIR}/COPYING.TXT" DESTINATION . RENAME COPYING.SoundTouch.txt COMPONENT app)
endif()
if(EXISTS "${shine_SOURCE_DIR}/COPYING")
  install(FILES "${shine_SOURCE_DIR}/COPYING" DESTINATION . RENAME COPYING.Shine.txt COMPONENT app)
endif()
# So os arquivos do app entram no pacote: sem o filtro por componente o CPack
# incluiria tambem toda a instalacao de desenvolvimento do JUCE (headers,
# juceaide) e do SoundTouch, que tem regras de install proprias (e o
# CPACK_INSTALL_CMAKE_PROJECTS nao resolve, porque o install do topo inclui
# os subdiretorios). O componente "app" e o unico empacotado.
set(CPACK_COMPONENTS_ALL app)
# Empacotadores de arquivo (TGZ/ZIP) ignoram componentes por padrao e
# empacotam TUDO (monolitico) — sem isto, o "dev" voltaria para dentro.
set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
set(CPACK_PACKAGE_NAME "ASH Studio 45 Native")
set(CPACK_PACKAGE_VENDOR "ASH Studio 45")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "ASH Studio 45 Native — DAW")
if(WIN32)
  set(CPACK_GENERATOR "ZIP")
elseif(APPLE)
  set(CPACK_GENERATOR "DragNDrop")
  set(CPACK_DMG_VOLUME_NAME "ASH Studio 45 Native")
else()
  set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)
