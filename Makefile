APP = build/Aoku.app/Contents/MacOS/Aoku

.PHONY: all run test clean

all: build/build.ninja
	@cmake --build build

build/build.ninja:
	@cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release

run: all
	@$(APP)

test: all
	@ctest --test-dir build --output-on-failure

clean:
	@rm -rf build
