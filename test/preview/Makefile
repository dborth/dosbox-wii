# Renders the controller screens (and the chrome they share) to PNG on a PC, with no console toolchain:
#   make -C test/preview            -> test/preview/out/*.png, and out/wide/*.png for 16:9
#   make -C test/preview SCALE=1    -> render at the Wii's 1x text size instead of 2x
#   make -C test/preview SAN=1      -> the same under the address and undefined-behaviour sanitizers (preview-san, out-san/)
# Needs FreeType and libpng headers, and python3.
CXX ?= g++
SCALE ?= 2
CXXFLAGS ?= -std=c++14 -O1 -g -Wall -Wno-unused-parameter
FT_CFLAGS ?= $(shell pkg-config --cflags freetype2 2>/dev/null || echo -I/usr/include/freetype2)
LIBS = $(shell pkg-config --libs freetype2 libpng 2>/dev/null || echo -lfreetype -lpng)

ROOT = ../..
SRC = $(ROOT)/source
SHARED = ../shared
# the sanitizer build keeps its own files, so switching never mixes objects
SAN ?= 0
ifeq ($(SAN),1)
SUFFIX = -san
SANFLAGS = -fsanitize=address,undefined -fno-sanitize=vptr -fno-sanitize-recover=undefined -fno-omit-frame-pointer
export ASAN_OPTIONS = detect_leaks=0
endif
GEN = gen$(SUFFIX)
OUT = out$(SUFFIX)
BIN = preview$(SUFFIX)
LIBGUI = $(addprefix $(SRC)/libgui/, GuiLayout.cpp GuiWindow.cpp GuiElement.cpp GuiLayoutSolver.cpp GuiGeometry.cpp GuiUi.cpp \
	GuiButton.cpp GuiShape.cpp GuiPaint.cpp GuiTheme.cpp GuiText.cpp GuiImage.cpp GuiImageData.cpp \
	GuiMeshCache.cpp GuiGlyph.cpp GuiSound.cpp GuiPopover.cpp GuiTooltip.cpp)
WIDGETS = $(addprefix $(SRC)/widgets/, GuiGameBrowser.cpp) $(SRC)/libgui/GuiScrollTouch.cpp $(SRC)/drivers/TouchGesture.cpp
APP = $(addprefix $(SRC)/menu/, controlsmodel.cpp controllerprofile.cpp controllerlayout.cpp controllerview.cpp controlsui.cpp menupage.cpp menupopover.cpp menutoggle.cpp games.cpp gameslist.cpp homeview.cpp menuicon.cpp) $(SRC)/menu/theme.cpp $(SRC)/stickmouse.cpp $(SRC)/stickkeys.cpp $(SHARED)/samplecontrols.cpp

all: $(OUT)/.stamp

$(GEN)/assets.cpp: $(wildcard $(ROOT)/data/images/*) $(wildcard $(ROOT)/data/fonts/*) gen_assets.py
	python3 gen_assets.py $(ROOT)/data images $(GEN)

INC = -I$(SRC) -I$(SRC)/menu -I$(SRC)/drivers -I$(SHARED) $(FT_CFLAGS) -I$(GEN)/stubs

# the console build trims FreeType down to three modules by hand; a host FreeType registers its own
$(GEN)/GuiTextRenderer.o: $(SRC)/libgui/GuiTextRenderer.cpp hostft.h
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $(INC) -include hostft.h -c -o $@ $<

$(BIN): preview.cpp hostgfx.cpp hoststubs.cpp $(GEN)/assets.cpp $(GEN)/GuiTextRenderer.o $(LIBGUI) $(WIDGETS) $(APP)
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $(INC) -o $@ $^ $(LIBS)

$(OUT)/.stamp: $(BIN)
	mkdir -p $(OUT)/wide
	./$(BIN) $(OUT) $(SCALE)
	./$(BIN) $(OUT)/wide $(SCALE) 856
	touch $@

clean:
	rm -rf preview preview-san gen gen-san out out-san diff

.PHONY: all clean
