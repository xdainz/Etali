# Convenience wrapper around CMake (Linux/macOS). On Windows use cmake directly.
BUILD_DIR = build
PREFIX ?= /usr/local

all: etali

etali:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$(PREFIX)
	cmake --build $(BUILD_DIR)
	cp $(BUILD_DIR)/etali etali

install: etali
	cmake --install $(BUILD_DIR) --prefix $(DESTDIR)$(PREFIX)

prepare:
	@echo "Installing dependencies..."
	@if command -v dnf >/dev/null; then sudo dnf install -y gcc-c++ cmake libcurl-devel jsoncpp-devel; \
	elif command -v apt-get >/dev/null; then sudo apt-get install -y g++ cmake libcurl4-openssl-dev libjsoncpp-dev; \
	elif command -v pacman >/dev/null; then sudo pacman -S --needed --noconfirm gcc cmake curl jsoncpp; \
	elif command -v zypper >/dev/null; then sudo zypper install -y gcc-c++ cmake libcurl-devel jsoncpp-devel; \
	elif command -v brew >/dev/null; then brew install cmake curl jsoncpp pkg-config; \
	else echo "Unknown package manager: install a C++17 compiler, cmake, libcurl and jsoncpp"; exit 1; fi

clean:
	@echo "Cleaning..."
	rm -rf $(BUILD_DIR) etali

.PHONY: all etali install prepare clean
