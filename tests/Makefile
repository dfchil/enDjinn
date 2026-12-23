CC ?= clang
PYTHON ?= python3
ROOT := ..
TARGET := core_safety_test
DEBUG_MENU_TARGET := debug_menu_test
TEXTURE_TARGET := texture_shim_test
FOG_TARGET := fog_test
CPP_API_TARGET := public_api_cpp_test
RESOURCE_TARGET := resource_safety_test
TRANSLUCENT_SORT_TARGET := translucent_sort_test
WEB_FRAME_TARGET := web_frame_test
RENDER_HOOKS_TARGET := render_hooks_test
MODIFIER_VISUAL_BUILD := $(CURDIR)/build/deep-modifiers-pc
MODIFIER_VISUAL_BINARY := $(MODIFIER_VISUAL_BUILD)/enj_deep_modifiers
MODIFIER_BENCH_APP := $(CURDIR)/apps/modifier_benchmark
MODIFIER_BENCH_BUILD := $(CURDIR)/build/modifier-benchmark-pc
MODIFIER_BENCH_BINARY := $(MODIFIER_BENCH_BUILD)/modifier_benchmark
FRAME_PACING_APP := $(CURDIR)/apps/frame_pacing
SPLASH_APP := $(CURDIR)/apps/splash
SPLASH_PREVIEW_APP := $(CURDIR)/apps/splash_preview
SPLASH_PREVIEW_BUILD := $(CURDIR)/build/splash-preview-pc
SPLASH_PREVIEW := $(SPLASH_PREVIEW_BUILD)/splash_preview
SPLASH_PREVIEW_FRAMES := $(CURDIR)/build/splash-preview-frames
FOG_APP := $(CURDIR)/apps/fog
PUBLIC_HEADERS := $(notdir $(wildcard $(ROOT)/include/enDjinn/*.h))
CFLAGS := -std=gnu23 -Wall -Wextra -Werror \
	-I$(ROOT)/backends/pc-endjinn/include -I$(ROOT)/include \
	-DENJ_CBASEPATH=\"/tmp/\"

check: public-headers $(CPP_API_TARGET) $(TARGET) $(DEBUG_MENU_TARGET) \
		$(RESOURCE_TARGET) $(TEXTURE_TARGET) $(FOG_TARGET) \
		$(TRANSLUCENT_SORT_TARGET) \
		$(WEB_FRAME_TARGET) $(RENDER_HOOKS_TARGET) $(RENDER_HOOKS_TARGET)_off
	./$(CPP_API_TARGET)
	./$(TARGET)
	./$(DEBUG_MENU_TARGET)
	./$(RESOURCE_TARGET)
	./$(TEXTURE_TARGET)
	./$(FOG_TARGET)
	./$(TRANSLUCENT_SORT_TARGET)
	./$(WEB_FRAME_TARGET)
	./$(RENDER_HOOKS_TARGET)
	./$(RENDER_HOOKS_TARGET)_off
	$(PYTHON) dctrace_decoder_test.py

public-headers:
	@for header in $(PUBLIC_HEADERS); do \
		$(CC) $(CFLAGS) -DENJ_INJECT_QFONT=1 -DENJ_DEBUG_MENU=1 -fsyntax-only \
			-include enDjinn/$$header -x c /dev/null || exit 1; \
	done

$(TARGET): core_safety_test.c $(ROOT)/code/enj_mode.c $(ROOT)/code/enj_bitmap.c
	$(CC) $(CFLAGS) $^ -o $@ -lm

# Includes the code under test, for its static helpers.
$(DEBUG_MENU_TARGET): debug_menu_test.c $(ROOT)/code/enj_debug_menu.c \
		$(ROOT)/code/enj_debug_menu_mode.c $(ROOT)/code/enj_mode.c
	$(CC) $(CFLAGS) -DENJ_INJECT_QFONT=1 -DENJ_DEBUG_MENU=1 \
		debug_menu_test.c $(ROOT)/code/enj_mode.c -o $@

# Built with the per-renderer hooks and without them.
$(RENDER_HOOKS_TARGET): render_hooks_test.c $(ROOT)/code/enj_render.c
	$(CC) $(CFLAGS) -DENJ_RENDER_ITEM_HOOKS=1 $^ -o $@

$(RENDER_HOOKS_TARGET)_off: render_hooks_test.c $(ROOT)/code/enj_render.c
	$(CC) $(CFLAGS) $^ -o $@

$(RESOURCE_TARGET): resource_safety_test.c $(ROOT)/code/enj_texture.c
	$(CC) $(CFLAGS) $^ -o $@

$(TEXTURE_TARGET): texture_shim_test.cpp $(ROOT)/backends/host-common/host_pvr.cpp
	$(CXX) -std=c++23 -Wall -Wextra -Werror \
		-I$(ROOT)/backends/pc-endjinn/include $^ -o $@

$(FOG_TARGET): fog_test.cpp $(ROOT)/backends/host-common/host_pvr.cpp \
		$(ROOT)/backends/host-common/host_fog.cpp
	$(CXX) -std=c++23 -Wall -Wextra -Werror \
		-I$(ROOT)/backends/pc-endjinn/include $^ -o $@

$(TRANSLUCENT_SORT_TARGET): translucent_sort_test.cpp \
		$(ROOT)/backends/host-common/host_translucent_sort.cpp
	$(CXX) -std=c++23 -Wall -Wextra -Werror \
		-I$(ROOT)/backends/host-common -I$(ROOT)/backends/pc-endjinn/include \
		$^ -o $@

$(WEB_FRAME_TARGET): web_frame_test.cpp \
		$(ROOT)/backends/web-endjinn/web_endjinn_frame.cpp \
		$(ROOT)/backends/host-common/host_pvr.cpp \
		$(ROOT)/backends/host-common/host_translucent_sort.cpp
	$(CXX) -std=c++23 -Wall -Wextra -Werror \
		-I$(ROOT)/backends/host-common \
		-I$(ROOT)/backends/pc-endjinn/include $^ -o $@

modifier-volume-visual:
	$(MAKE) -C $(ROOT)/examples/enj_deep_modifiers ENJ_TARGET=pc-endjinn \
		ENJ_HOST_BUILD_DIR=$(MODIFIER_VISUAL_BUILD) \
		ENJ_HOST_BINDIR=$(MODIFIER_VISUAL_BUILD) \
		ENJ_HOST_TARGET=$(MODIFIER_VISUAL_BINARY) \
		ENJ_HOST_APP_CPPFLAGS=-DENJ_DEEP_MODIFIERS_TEST_CONTROLS
	$(PYTHON) modifier_volume_visual_regression.py \
		--binary $(MODIFIER_VISUAL_BINARY)

modifier-volume-visual-update:
	$(MAKE) -C $(ROOT)/examples/enj_deep_modifiers ENJ_TARGET=pc-endjinn \
		ENJ_HOST_BUILD_DIR=$(MODIFIER_VISUAL_BUILD) \
		ENJ_HOST_BINDIR=$(MODIFIER_VISUAL_BUILD) \
		ENJ_HOST_TARGET=$(MODIFIER_VISUAL_BINARY) \
		ENJ_HOST_APP_CPPFLAGS=-DENJ_DEEP_MODIFIERS_TEST_CONTROLS
	$(PYTHON) modifier_volume_visual_regression.py \
		--binary $(MODIFIER_VISUAL_BINARY) --update-reference

modifier-volume-web:
	$(MAKE) -C $(ROOT)/examples/enj_deep_modifiers ENJ_TARGET=web-endjinn

modifier-volume-web-visual: modifier-volume-web
	node web_modifier_visual_regression.mjs

modifier-volume-benchmark:
	$(MAKE) -C $(MODIFIER_BENCH_APP) \
		-f $(abspath $(ROOT)/base_link.mk) ENJ_TARGET=pc-endjinn \
		ENJ_HOST_BUILD_DIR=$(MODIFIER_BENCH_BUILD) \
		ENJ_HOST_BINDIR=$(MODIFIER_BENCH_BUILD) \
		ENJ_HOST_TARGET=$(MODIFIER_BENCH_BINARY)
	$(PYTHON) modifier_volume_benchmark.py $(MODIFIER_BENCH_BINARY)

# Built in the app's own build/pc-endjinn, where the program finds its
# shaders when run from the app's folder.
fog-visual:
	$(MAKE) -C $(FOG_APP) -f $(abspath $(ROOT)/base_link.mk) \
		ENJ_TARGET=pc-endjinn
	$(PYTHON) fog_visual_test.py \
		--binary $(FOG_APP)/build/pc-endjinn/fog

frame-pacing-hw:
	$(MAKE) -C $(FRAME_PACING_APP) -f $(abspath $(ROOT)/base_link.mk) \
		ENJ_TARGET=dreamcast
	$(PYTHON) frame_pacing_hw.py $(FRAME_PACING_APP)/bin/frame_pacing.elf

# The splash on pc-endjinn, offscreen at 60 frames a second, every frame
# saved in build/splash-preview-frames and made into a film. It runs in its
# build folder, where pc-endjinn finds its shaders.
splash-preview:
	$(MAKE) -C $(SPLASH_PREVIEW_APP) -f $(abspath $(ROOT)/base_link.mk) ENJ_TARGET=pc-endjinn \
		ENJ_HOST_BUILD_DIR=$(SPLASH_PREVIEW_BUILD) \
		ENJ_HOST_BINDIR=$(SPLASH_PREVIEW_BUILD) \
		ENJ_HOST_TARGET=$(SPLASH_PREVIEW)
	mkdir -p $(SPLASH_PREVIEW_FRAMES)
	cd $(SPLASH_PREVIEW_BUILD) && ENJ_OFFSCREEN_CAPTURE=1 ENJ_NATIVE_COMPOSITION_RASTER=1 \
		$(SPLASH_PREVIEW) $(SPLASH_PREVIEW_FRAMES)
	ffmpeg -loglevel error -y -framerate 60 -i $(SPLASH_PREVIEW_FRAMES)/%04d.ppm \
		-c:v libx264 -pix_fmt yuv420p splash_preview.mp4

# The run's console log has the SPLASH line; late=0 means every frame made
# its refresh.
splash-hw:
	$(MAKE) -C $(SPLASH_APP) -f $(abspath $(ROOT)/base_link.mk) ENJ_TARGET=dreamcast OPTLEVEL=2
	@set -e; run=$$(mktemp -d); cp $(SPLASH_APP)/bin/splash.elf $$run/; \
		dctool-run -T 60 -o $$run $$run/splash.elf; \
		grep "SPLASH ticks" $$run/console.log; grep -q " late=0 " $$run/console.log

$(CPP_API_TARGET): public_api_cpp_test.cpp
	$(CXX) -std=c++23 -Wall -Wextra -Werror \
		-I$(ROOT)/backends/pc-endjinn/include -I$(ROOT)/include \
		-DENJ_CBASEPATH=\"/tmp/\" -DENJ_INJECT_QFONT=1 -DENJ_DEBUG_MENU=1 $< -o $@

clean:
	rm -f $(TARGET) $(DEBUG_MENU_TARGET) $(TEXTURE_TARGET) $(CPP_API_TARGET) \
		$(RESOURCE_TARGET) $(TRANSLUCENT_SORT_TARGET) $(WEB_FRAME_TARGET) \
		$(RENDER_HOOKS_TARGET) $(RENDER_HOOKS_TARGET)_off splash_preview.mp4
	rm -rf build $(FRAME_PACING_APP)/bin $(FRAME_PACING_APP)/build $(SPLASH_APP)/bin $(SPLASH_APP)/build

.PHONY: check clean public-headers frame-pacing-hw splash-preview splash-hw modifier-volume-visual \
	modifier-volume-visual-update modifier-volume-web \
	modifier-volume-web-visual modifier-volume-benchmark
