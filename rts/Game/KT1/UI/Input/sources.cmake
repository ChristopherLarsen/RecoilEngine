# KT1 input family (LUA-FREE D19 to D22): pointer, camera, order and key input of the player
kt1_system(NAMES InputSelect InputKeys InputEdge InputDialog InputStart InputQueue InputMinimap InputFormation InputCamera InputView InputCursor InputReticle FAMILY input SOURCES KT1InputSelect.cpp KT1InputKeys.cpp KT1InputEdge.cpp KT1InputDialog.cpp KT1InputStart.cpp KT1InputQueue.cpp KT1InputMinimap.cpp KT1InputFormation.cpp KT1InputCamera.cpp KT1InputView.cpp KT1InputCursor.cpp KT1InputReticle.cpp)
kt1_system(NAMES HudInput FAMILY hud SOURCES KT1InputActions.cpp InputQuit.cpp InputGlue.cpp)
