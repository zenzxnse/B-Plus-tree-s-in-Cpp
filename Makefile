CXX = g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra

SRCS = $(wildcard src/*.cpp)
BINS = $(patsubst src/%.cpp,bin/%,$(SRCS))

.PHONY: all run clean

all: $(BINS)

bin/%: src/%.cpp
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) -o $@ $<

run: all
	@for b in $(sort $(BINS)); do \
		echo "=================================================================="; \
		echo "RUN $$b"; \
		echo "=================================================================="; \
		./$$b; \
		echo; \
	done

clean:
	rm -rf bin
