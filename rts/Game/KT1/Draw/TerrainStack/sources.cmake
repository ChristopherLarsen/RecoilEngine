# KT1 draw system TerrainStack (RND-001 v2 R3, R4, R6, R8): the map's ground stack as the SMF ground's map shader.
kt1_system(NAMES TerrainStack SOURCES KT1TerrainStack.cpp)
list(APPEND KT1_SOURCES "${CMAKE_CURRENT_LIST_DIR}/StackLoad.cpp" "${CMAKE_CURRENT_LIST_DIR}/HillShadeDraw.cpp" "${CMAKE_CURRENT_LIST_DIR}/GroundPicture.cpp")
