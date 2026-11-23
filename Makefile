CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter
INCLUDES := -Iimgui/lib -Iimgui/lib/backend
SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS   := $(shell sdl2-config --libs)
LDLIBS   := $(SDL_LIBS) -lGL -ldl -lpthread

TARGET := system-monitor

APP_SRC := main.cpp system.cpp mem.cpp network.cpp
IMGUI_SRC := \
	imgui/lib/imgui.cpp \
	imgui/lib/imgui_draw.cpp \
	imgui/lib/imgui_tables.cpp \
	imgui/lib/imgui_widgets.cpp \
	imgui/lib/imgui_demo.cpp \
	imgui/lib/backend/imgui_impl_sdl.cpp \
	imgui/lib/backend/imgui_impl_opengl3.cpp

SRC := $(APP_SRC) $(IMGUI_SRC)
OBJ := $(SRC:.cpp=.o)

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CXX) $(OBJ) -o $@ $(LDLIBS)

%.o: %.cpp header.h
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(SDL_CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJ) $(TARGET)

.PHONY: all clean
