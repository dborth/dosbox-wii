# Host tests for the controls model (no console toolchain, no FreeType):
#   make -C test/model          -> builds and runs model_test
CXX ?= g++
CXXFLAGS ?= -std=c++14 -O1 -g -Wall -Wno-unused-parameter
ROOT = ../..
FT_CFLAGS ?= $(shell pkg-config --cflags freetype2 2>/dev/null || echo -I/usr/include/freetype2)
SRC = $(ROOT)/source
SHARED = ../shared

model_test: model_test.cpp $(SRC)/menu/controlsmodel.cpp $(SRC)/menu/controllerprofile.cpp $(SRC)/menu/controllerlayout.cpp $(SRC)/inputlogic.cpp $(SRC)/stickmouse.cpp $(SRC)/stickkeys.cpp $(SHARED)/samplecontrols.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC) -I$(SRC)/menu -I$(SRC)/drivers -I$(SHARED) -DSRC_DIR='"$(abspath $(SRC))"' -o $@ $^

mapper_test: mapper_test.cpp $(SRC)/menu/controlsmapper.cpp $(SRC)/menu/controlsmodel.cpp $(SRC)/stickmouse.cpp $(SRC)/stickkeys.cpp $(SHARED)/samplecontrols.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC) -I$(SRC)/menu -I$(SRC)/drivers -I$(SHARED) -DSRC_DIR='"$(abspath $(SRC))"' -o $@ $^

dosprogram_test: dosprogram_test.cpp $(SRC)/dosprogram.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC) -DSRC_DIR='"$(abspath $(SRC))"' -o $@ $^

games_test: games_test.cpp $(SRC)/menu/games.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC)/menu -o $@ $^

gameslist_test: gameslist_test.cpp $(SRC)/menu/gameslist.cpp $(SRC)/menu/games.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC)/menu -o $@ $^

autoboot_test: autoboot_test.cpp $(SRC)/autoboot.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC) -o $@ $^

nav_test: nav_test.cpp $(SRC)/libgui/GuiLayoutSolver.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC) -I$(SRC)/libgui -o $@ $^

gamesave_test: gamesave_test.cpp $(SRC)/menu/gamesave.cpp $(SRC)/menu/games.cpp
	$(CXX) $(CXXFLAGS) -I$(SRC)/menu -o $@ $^

videooutput_test: videooutput_test.cpp $(SRC)/drivers/VideoOutputModes.h $(SRC)/drivers/EmulatorVideoSettings.h
	$(CXX) $(CXXFLAGS) -I$(SRC) -o $@ videooutput_test.cpp

busy_test: busy_test.cpp $(SRC)/menu/menubusypacer.h
	$(CXX) $(CXXFLAGS) -I$(SRC)/menu -o $@ busy_test.cpp

# Touch: the contact tracker, the gesture recognizer and the InputController's pointer and A button as they follow
# them, and scrolling by touch (both are the libgui tests, run against this tree's copy). They use the real
# InputController, so they need the FreeType headers (Platform.h), and run under the address and undefined-behaviour
# sanitizers.
touch_test: touch_test.cpp $(SRC)/drivers/TouchGesture.cpp $(SRC)/drivers/TouchGesture.h $(SRC)/drivers/InputTouch.h $(SRC)/drivers/InputController.cpp $(SRC)/drivers/InputController.h
	$(CXX) -std=c++14 -O1 -g -Wall -Wno-unused-parameter -fsanitize=address,undefined -fno-omit-frame-pointer -I$(SRC) $(FT_CFLAGS) -o $@ touch_test.cpp $(SRC)/drivers/TouchGesture.cpp $(SRC)/drivers/InputController.cpp

scroll_test: scroll_test.cpp $(SRC)/libgui/GuiScroll.h $(SRC)/libgui/GuiScrollTouch.cpp $(SRC)/libgui/GuiScrollTouch.h $(SRC)/drivers/TouchGesture.cpp $(SRC)/drivers/InputController.cpp
	$(CXX) -std=c++14 -O1 -g -Wall -Wno-unused-parameter -fsanitize=address,undefined -fno-omit-frame-pointer -I$(SRC) $(FT_CFLAGS) -o $@ scroll_test.cpp $(SRC)/libgui/GuiScrollTouch.cpp $(SRC)/drivers/TouchGesture.cpp $(SRC)/drivers/InputController.cpp

check: touch_test scroll_test model_test mapper_test dosprogram_test games_test gameslist_test gamesave_test autoboot_test nav_test busy_test videooutput_test
	./touch_test
	./scroll_test
	./model_test
	./mapper_test
	./dosprogram_test
	./games_test
	./gameslist_test
	./gamesave_test
	./autoboot_test
	./nav_test
	./busy_test
	./videooutput_test

all: check

clean:
	rm -f touch_test scroll_test model_test mapper_test dosprogram_test games_test gameslist_test gamesave_test nav_test busy_test videooutput_test

.PHONY: all check clean
