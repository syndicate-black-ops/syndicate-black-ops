# The updater (src/cl_dll/updater, docs/UPDATER.md). Included from cmake/sbo_client.cmake after the VGUI2 extension
# (dladdr on Linux: the client links ${CMAKE_DL_LIBS} already).
#   plain C++ (no SDK or SBO headers): updater_*.cpp + slhdsa-c (external/slhdsa-c: SLH-DSA verify, SHA-2 only)
#                                     -> OBJECT library sbo_updater_core, its own flags
#   SDK world: vgui2/sbo_update_http.cpp (Steam's HTTP), vgui2/sbo_update_window.cpp (dialog, cvar, commands)
#              -> sbo_vgui2_sdk
#
# Settings (one place; scripts/updater_release.py and the release workflow read the defaults from here):
set(SBO_UPDATE_REPO "syndicate-black-ops/syndicate-black-ops" CACHE STRING
    "GitHub repository (owner/name) whose releases the updater reads; empty: no update checks")
set(SBO_UPDATE_SLHDSA_PUBKEY "161144846072384f548884edd479442104fd86bb615d4d4d6458a87e3ecdb91164d228b51c08d39a5188b71952829e049cfb5f05794674ddd92e51396835cce0" CACHE STRING
    "SLH-DSA-SHA2-256s public key (128 hex digits) that signs the releases' manifest.json; empty: notice only, no install")
option(SBO_UPDATE_PRERELEASES "The updater also offers GitHub pre-releases (test builds only)" OFF)
# Release tooling only (not built into the game): ON = every release also carries manifest.json.sig, the Ed25519
# signature older games check, and the release fails without the Ed25519 key; OFF = no Ed25519 signature, and the
# release text carries the hidden marker that makes older games say "install it by hand".
set(SBO_UPDATE_LEGACY_ED25519 ON)

if(NOT SBO_UPDATE_SLHDSA_PUBKEY STREQUAL "" AND NOT SBO_UPDATE_SLHDSA_PUBKEY MATCHES "^[0-9a-fA-F]+$")
  message(FATAL_ERROR "SBO_UPDATE_SLHDSA_PUBKEY is not hex")
endif()
string(LENGTH "${SBO_UPDATE_SLHDSA_PUBKEY}" _sbo_key_len)
if(NOT _sbo_key_len EQUAL 0 AND NOT _sbo_key_len EQUAL 128)
  message(FATAL_ERROR "SBO_UPDATE_SLHDSA_PUBKEY has ${_sbo_key_len} hex digits, not 128")
endif()
if(_sbo_key_len EQUAL 0 AND NOT SBO_UPDATE_REPO STREQUAL "" AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo|MinSizeRel)$")
  message(FATAL_ERROR "release builds need SBO_UPDATE_SLHDSA_PUBKEY (the updater could not install updates)")
endif()

set(SBO_UPDATER_DIR "${SBO_SRC_DIR}/cl_dll/updater")
set(SBO_SLHDSA_DIR "${SBO_SRC_DIR}/../external/slhdsa-c")
get_filename_component(SBO_SLHDSA_DIR "${SBO_SLHDSA_DIR}" ABSOLUTE)

add_library(sbo_updater_core OBJECT
  ${SBO_UPDATER_DIR}/updater_json.cpp
  ${SBO_UPDATER_DIR}/updater_core.cpp
  ${SBO_UPDATER_DIR}/updater_sha256.cpp
  ${SBO_UPDATER_DIR}/updater_crypto.cpp
  ${SBO_UPDATER_DIR}/updater_install.cpp
  ${SBO_UPDATER_DIR}/updater_client.cpp
  ${SBO_SLHDSA_DIR}/slh_dsa.c
  ${SBO_SLHDSA_DIR}/slh_sha2.c
  ${SBO_SLHDSA_DIR}/sha2_256.c
  ${SBO_SLHDSA_DIR}/sha2_512.c)
target_include_directories(sbo_updater_core PRIVATE ${SBO_UPDATER_DIR} ${SBO_SLHDSA_DIR} ${SBO_SRC_DIR}/cl_dll/vgui2)
set_target_properties(sbo_updater_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(WIN32)
  target_compile_definitions(sbo_updater_core PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  target_compile_options(sbo_updater_core PRIVATE /EHsc /Zi)
else()
  target_compile_options(sbo_updater_core PRIVATE -fPIC -fvisibility=hidden -fno-gnu-unique)
endif()
target_sources(client PRIVATE $<TARGET_OBJECTS:sbo_updater_core>)

target_sources(sbo_vgui2_sdk PRIVATE ${SBO_VGUI2_DIR}/sbo_update_http.cpp ${SBO_VGUI2_DIR}/sbo_update_window.cpp)
set_source_files_properties(${SBO_VGUI2_DIR}/sbo_update_window.cpp PROPERTIES COMPILE_DEFINITIONS
  "SBO_UPDATE_REPO=\"${SBO_UPDATE_REPO}\";SBO_UPDATE_SLHDSA_PUBKEY=\"${SBO_UPDATE_SLHDSA_PUBKEY}\";SBO_UPDATE_PRERELEASES=$<BOOL:${SBO_UPDATE_PRERELEASES}>")
