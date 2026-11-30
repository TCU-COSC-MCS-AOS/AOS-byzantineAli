CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic

.PHONY: all

all: build/om_sim

build/om_sim: src/main.cpp
	mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $< $(LDFLAGS) $(LDLIBS) -o $@
