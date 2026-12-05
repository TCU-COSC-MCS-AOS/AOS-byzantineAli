CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic
SOURCES := src/main.cpp src/om.cpp

.PHONY: all

all: build/om_sim

build/om_sim: $(SOURCES) src/om.hpp
	mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $(SOURCES) $(LDFLAGS) $(LDLIBS) -o $@
