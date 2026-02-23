# Makefile for Matching Engine
# 
# Project structure:
#   include/           - Header files
#   include/exchange/  - Exchange domain headers (types, orderbook, engine)
#   src/               - Implementation files
#   build/             - Build artifacts

CXX := g++
CXXFLAGS := -std=c++20 -Wall -Wextra -O2 -g -I/opt/homebrew/include
LIBS := -L/opt/homebrew/lib -lfmt -lzmq # Link with fmt library on local 
INCLUDES := -I./include/exchange

BUILD_DIR := build
SRC_DIR := src

# Main executable
ENGINE := $(BUILD_DIR)/matching_engine

# Source files
SRCS := $(SRC_DIR)/orderbook.cpp \
        $(SRC_DIR)/Matchingengine.cpp \
        $(SRC_DIR)/main.cpp

# Object files (replace src/ with build/ and .cpp with .o)
OBJS := $(BUILD_DIR)/orderbook.o \
        $(BUILD_DIR)/Matchingengine.o \
        $(BUILD_DIR)/main.o

# Libraries needed


.PHONY: all clean run

all: $(ENGINE)

# Link final executable
$(ENGINE): $(OBJS)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LIBS)

# Compile object files
$(BUILD_DIR)/orderbook.o: $(SRC_DIR)/orderbook.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/Matchingengine.o: $(SRC_DIR)/Matchingengine.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/main.o: $(SRC_DIR)/main.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

# Run the engine
run: $(ENGINE)
	./$(ENGINE)

clean:
	rm -rf $(BUILD_DIR)

# Show what will be built
info:
	@echo "Sources: $(SRCS)"
	@echo "Objects: $(OBJS)"
	@echo "Target:  $(ENGINE)"