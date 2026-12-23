LLVM_FLAGS = $(shell llvm-config --cxxflags --ldflags --system-libs --libs core)
LLVM_FLAGS := $(filter-out -std=c++17,$(LLVM_FLAGS))
MSG ?= "PUSH"

all:
	clang++ -std=c++20 main.cpp -o vnc $(LLVM_FLAGS)

git:
	git add .
	git commit -m "$(MSG)"
	git push