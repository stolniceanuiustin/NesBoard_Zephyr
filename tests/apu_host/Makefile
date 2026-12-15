# Host-side tests for the APU (runs on the PC, no Zephyr needed).
#   make        build and run
CXX ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -g -I../../app/include

SRCS = ../../app/src/apu/apu.cpp ../../app/src/apu/apu_pulse.cpp ../../app/src/apu/apu_triangle.cpp

test_apu: test_apu.cpp $(SRCS) ../../app/include/apu.h
	$(CXX) $(CXXFLAGS) test_apu.cpp $(SRCS) -o $@

.PHONY: run clean
run: test_apu
	./test_apu
clean:
	rm -f test_apu
