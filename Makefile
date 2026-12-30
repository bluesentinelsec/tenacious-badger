.DEFAULT_GOAL := debug
CMAKE ?= cmake
CTEST ?= ctest

.PHONY: debug release test sanitizer thread-sanitizer fmt check-format doc tags clean install

# TB_INSTALL_DEBUG=ON installs the debug preset. The default is release.
# TB_INSTALL_PREFIX overrides the user prefix; only the default prefix is
# added to PATH.
ifeq ($(TB_INSTALL_DEBUG),ON)
TB_INSTALL_PRESET := debug
TB_INSTALL_CONFIG := Debug
TB_INSTALL_FLAG := ON
else
TB_INSTALL_PRESET := release
TB_INSTALL_CONFIG := Release
TB_INSTALL_FLAG := OFF
endif
TB_INSTALL_PREFIX ?= $(HOME)/.local

debug:
	$(CMAKE) --preset debug
	$(CMAKE) --build --preset debug

release:
	$(CMAKE) --preset release
	$(CMAKE) --build --preset release
	$(CTEST) --preset release

test: debug
	$(CTEST) --preset debug

sanitizer:
	$(CMAKE) --preset sanitizer
	$(CMAKE) --build --preset sanitizer
	$(CTEST) --preset sanitizer

thread-sanitizer:
	$(CMAKE) --preset thread-sanitizer
	$(CMAKE) --build --preset thread-sanitizer
	$(CTEST) --preset thread-sanitizer

fmt:
	$(CMAKE) -DTB_FORMAT_MODE=write -P cmake/Format.cmake

check-format:
	$(CMAKE) -DTB_FORMAT_MODE=check -P cmake/Format.cmake

doc: debug
	@command -v doxygen >/dev/null || { echo "Doxygen is optional and must already be installed."; exit 1; }
	@(cat Doxyfile; echo "PROJECT_NUMBER = $$(cat VERSION)") | doxygen -

tags:
	ctags

clean:
	$(CMAKE) -E rm -rf build/debug build/release build/sanitizer build/thread-sanitizer

install:
	$(CMAKE) --preset $(TB_INSTALL_PRESET) -DTB_INSTALL_DEBUG=$(TB_INSTALL_FLAG)
	$(CMAKE) --build --preset $(TB_INSTALL_PRESET) --target badger --target badger_static --target badger_test --target badger-pack --target badger-icon --target badger_studio
	$(CMAKE) --install build/$(TB_INSTALL_PRESET) --config $(TB_INSTALL_CONFIG) --prefix "$(TB_INSTALL_PREFIX)"
	@if [ "$(TB_INSTALL_PREFIX)" = "$(HOME)/.local" ]; then sh scripts/install-unix-path.sh "$(HOME)/.local/bin"; fi
