cmake_minimum_required(VERSION 3.25)

# The confirmed selection is supplied by the host/build invocation. No install path
# belongs in this project; package failure never selects an Engine source checkout.
if(NOT IS_ABSOLUTE "${PIXIE_SDK_ROOT}" OR NOT EXISTS "${PIXIE_SDK_ROOT}/sdk.json")
    message(FATAL_ERROR "Select an installed PIXIE_SDK_ROOT before configuring this project.")
endif()
project(WarehouseLab LANGUAGES C CXX)
set(PIXIE_ENGINE_MODE PACKAGE)
include("${PIXIE_SDK_ROOT}/cmake/PixieProject.cmake")

pixie_game(WarehouseLab
    CANDIDATE_AUTHORING ASSETS models/body-gold.glb models/body-blue.glb models/body-dark.glb models/chrome.glb
           models/amber.glb models/ceramic.glb models/glass.glb models/frost.glb
           models/pendant-on.glb models/pendant-red.glb models/pendant-green.glb models/pendant-blue.glb
           models/shinigami-chalk.glb models/shinigami-copper.glb models/shinigami-slate.glb
           fonts/inter-regular.ttf fonts/inter-license.txt
    SOURCES src/WarehouseLabProject.cpp
)

# BEGIN PIXIE COMPONENT SOURCES (managed)
pixie_project_components()
# END PIXIE COMPONENT SOURCES (managed)
