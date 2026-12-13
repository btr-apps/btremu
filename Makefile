SHELL := /bin/sh
BTRC ?= $(shell command -v btrcc 2>/dev/null || command -v btrcpy 2>/dev/null || echo "nix run --no-warn-dirty .\#btrcpy --")
BTRC_NATIVE_PLAN ?= $(shell command -v btrc-native-plan 2>/dev/null || echo "nix run --no-warn-dirty .\#btrc-native-plan --")
BTRC_BUILD ?= $(shell command -v btrc-build 2>/dev/null || echo "$(CURDIR)/$(BUILD)/tools/btrc-build")
BTRC_UI_PREVIEW ?= $(shell command -v btrc-ui-preview 2>/dev/null || echo "$(CURDIR)/$(BUILD)/tools/btrc-ui-preview")
BTRC_FORMAT ?= $(shell command -v btrc-format 2>/dev/null || echo "btrc-format")
CC ?= cc
CFLAGS ?= -Wno-unknown-warning-option -Wno-incompatible-pointer-types-discards-qualifiers -Wno-discarded-qualifiers
TRANSPILE := $(BTRC) --strict-imports --no-cache

BUILD := build
SOURCES := $(shell find src tests/contracts \( -name '*.btrc' -o -name '*.h' \) | sort)
RENDERER_SOURCES := $(shell find src/renderer \( -name '*.btrc' -o -name '*.h' \) | sort)
SEMU_BIN := $(BUILD)/semu
CONTRACTS_BIN := $(BUILD)/contracts
LIBRARY_QA_BIN := $(BUILD)/library-qa
STEAM_PACKAGE := $(BUILD)/steam-cli
BEZEL_TREE := $(BUILD)/bezel-tree
TARGET ?= linux-desktop
ASSET_ROOT ?= $(BUILD)/nix/result
PORT ?= 8080
CACHE_DIR ?= $(HOME)/.cache/nix-cache

.PHONY: all build ui-build ui-test ui-audit library-qa check format test repository-check bezel-tree render-host configs nix nix-check nix-eval prepare doctor cache cache-all cache-serve clean help

all: build ## Build the semu CLI

build: $(SEMU_BIN)

$(STEAM_PACKAGE): flake.lock
	@mkdir -p "$(BUILD)"
	ln -sfn "$$(nix eval --raw --no-warn-dirty '.#lib.steamPackage')" $@

$(SEMU_BIN): ENTRY = src/semu.btrc
$(CONTRACTS_BIN): ENTRY = tests/contracts/main.btrc
$(LIBRARY_QA_BIN): ENTRY = tests/integration/library_qa.btrc
$(LIBRARY_QA_BIN): tests/integration/library_qa.btrc
$(SEMU_BIN) $(CONTRACTS_BIN) $(LIBRARY_QA_BIN): $(SOURCES) Makefile btrc.toml btrc.lock flake.lock | $(STEAM_PACKAGE)
	@mkdir -p "$(BUILD)"
	$(TRANSPILE) "$(CURDIR)/$(ENTRY)" -o "$@.c" --emit-link-plan "$@.link.json"
	$(BTRC_NATIVE_PLAN) --plan "$@.link.json" --generated-c "$@.c" --output "$@" \
		--cc "$(CC)" --optimization 1 --debug-info \
		$(addprefix --compile-flag=,$(CFLAGS)) $(addprefix --link-flag=,$(LDFLAGS) $(LIBS))

library-qa: $(SEMU_BIN) $(LIBRARY_QA_BIN) ## Verify the mapped library and launch plans using ASSET_ROOT and SEMU_TEST_ROM
	bash tests/integration/library-launch.sh "$(abspath $(SEMU_BIN))" "$(abspath $(ASSET_ROOT))" "$(SEMU_TEST_ROM)" "$(TARGET)" "$(abspath $(LIBRARY_QA_BIN))"

ui-build: | $(STEAM_PACKAGE) ## Build declarative .ui.toml shell via btrc-build
	"$(BTRC_BUILD)" build semu-ui

ui-test: | $(STEAM_PACKAGE) ## Run adaptive UI and gesture verification via btrc-build
	"$(BTRC_BUILD)" test ui ui-audit

ui-audit: ## Audit ui/semu.ui.toml and ui/library.ui.toml across all 7 canonical screen profiles
	"$(BTRC_UI_PREVIEW)" ui/semu.ui.toml --audit
	"$(BTRC_UI_PREVIEW)" ui/library.ui.toml --audit

check: ## Run pure-BTRC, class-LOC (<=2000, warn>500), and format gates via btrc-build
	"$(BTRC_BUILD)" check

format: ## Format all .btrc sources in place
	"$(BTRC_FORMAT)" write src tests

bezel-tree: ## Link the pinned Mega Bezel tree (slang shaders and packs) at build/bezel-tree
	@mkdir -p "$(BUILD)"
	nix build --no-warn-dirty --out-link "$(BEZEL_TREE)" ".#bezel-tree"

repository-check: ## Reject unreviewed media and generated files in the Git index
	tests/integration/repository-content.sh

test: $(CONTRACTS_BIN) bezel-tree repository-check ## Run the contract tests against the real config tree
	SEMU_PROJECT="$(CURDIR)" SEMU_BEZEL_TREE="$(CURDIR)/$(BEZEL_TREE)/share/semu/bezel/shaders" "$(CURDIR)/$(CONTRACTS_BIN)"

configs: $(SEMU_BIN) ## Emit ES-DE documents and emulator profiles for TARGET
	"$(CURDIR)/$(SEMU_BIN)" build configs --target "$(TARGET)" --project "$(CURDIR)" \
		--asset-root "$(abspath $(ASSET_ROOT))" --output "$(CURDIR)/$(BUILD)/targets/$(TARGET)"

render-host: $(BUILD)/render-host ## The real renderer offscreen on macOS for tests/visual/render.sh

$(BUILD)/render-host.c: tests/visual/render_host.btrc $(RENDERER_SOURCES)
	@mkdir -p "$(BUILD)"
	$(TRANSPILE) --no-dce "$(CURDIR)/tests/visual/render_host.btrc" -o "$(CURDIR)/$@"

$(BUILD)/render-host: $(BUILD)/render-host.c
	librashader="$$(nix build --no-warn-dirty --no-link --print-out-paths "path:$(CURDIR)/src/renderer#librashader")" && \
	$(CC) -std=c11 -O2 -w -DGL_SILENCE_DEPRECATION -DLIBRA_RUNTIME_OPENGL=1 -DSTB_IMAGE_IMPLEMENTATION -DSTBI_ONLY_PNG -DSTBI_ONLY_JPEG \
		-I"$(CURDIR)/src/renderer" -I"$$librashader/include" "$(CURDIR)/$<" -o "$(CURDIR)/$@" \
		-L"$$librashader/lib" -Wl,-rpath,"$$librashader/lib" -lrashader -framework OpenGL -lm

nix: ## Build the composed bundle (CLI, ES-DE, emulators) at build/nix/result
	@mkdir -p "$(BUILD)/nix"
	nix build --no-warn-dirty --out-link "$(BUILD)/nix/result" ".#semu"

nix-check: ## Build and run every flake check for this system
	nix flake check --no-warn-dirty

nix-eval: ## Evaluate every flake output without building
	nix flake check --no-warn-dirty --no-build

prepare: nix ## Install ES-DE documents and settings for TARGET using the built bundle
	"$(CURDIR)/$(BUILD)/nix/result/bin/semu" prepare --target "$(TARGET)"

doctor: $(SEMU_BIN) ## Show resolved paths and what is missing for TARGET
	"$(CURDIR)/$(SEMU_BIN)" doctor --target "$(TARGET)" --project "$(CURDIR)" --asset-root "$(abspath $(ASSET_ROOT))"

cache: ## Build this host's .github/ci/targets.nix attrs, sign them, and add them to build/cache
	packaging/cache/publish.sh

cache-all: ## The same for the whole product (the composed bundle and the Deck release)
	packaging/cache/publish.sh --all

cache-serve: $(SEMU_BIN) ## Serve build/cache over HTTP for the other machines (PORT=8080)
	@printf 'serving %s on port %s; substituter: http://%s.local:%s\n' "$(CACHE_DIR)" "$(PORT)" "$$(hostname)" "$(PORT)"
	@"$(CURDIR)/$(SEMU_BIN)" cache serve --port "$(PORT)" --dir "$(CACHE_DIR)"

clean:
	rm -rf "$(BUILD)"

help:
	@grep -E '^[a-zA-Z_-]+:.*?## .*$$' $(MAKEFILE_LIST) | awk 'BEGIN {FS = ":.*?## "}; {printf "  %-12s %s\n", $$1, $$2}'
