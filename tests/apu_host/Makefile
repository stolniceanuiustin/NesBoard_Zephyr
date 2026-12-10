# Host-side tests for the APU (runs on the PC, no Zephyr needed).
#   make        build and run
CXX ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -g -I../../app/include

test_apu: test_apu.cpp ../../app/src/apu/apu.cpp ../../app/include/apu.h
	$(CXX) $(CXXFLAGS) test_apu.cpp ../../app/src/apu/apu.cpp -o $@

.PHONY: run clean
run: test_apu
	./test_apu
clean:
	rm -f test_apu
