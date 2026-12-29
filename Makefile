CXX      ?= clang++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -O2 -Iinclude
TARGET   := build/stock_sim

SRCS := src/main.cpp \
        $(wildcard src/io/*.cpp) \
        $(wildcard src/order/*.cpp) \
        $(wildcard src/simulator/*.cpp) \
        $(wildcard src/trading/*.cpp)

.PHONY: all run plot clean

all: $(TARGET)

$(TARGET): $(SRCS)
	@mkdir -p $(dir $(TARGET))
	$(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET)

run: $(TARGET)
	./$(TARGET)

plot:
	python3 data_processing/visualize.py

clean:
	rm -rf build *.csv data_processing/output
