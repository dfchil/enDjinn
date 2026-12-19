# Intended use of this file is to symlink to it from the project directory you
# want to build, and then run make from that directory. This keeps project files
# separate from enDjinn source files and allows enDjinn to be updated in place.

ENJ_MAKEFILE := $(abspath $(lastword $(MAKEFILE_LIST)))
ENJ_REAL_MAKEFILE := $(realpath $(ENJ_MAKEFILE))
ENJDIR := $(dir $(ENJ_REAL_MAKEFILE))
ENJ_BASEDIR := $(ENJDIR)
ENJ_TARGET ?= dreamcast

# Redefine variables in ./local.cfg.mk as necessary.
include ${ENJDIR}cfg.mk
ifneq (,$(wildcard ./local.cfg.mk))
  include ./local.cfg.mk
endif

# WebAssembly SIMD is opt-in so applications can retain a scalar compatibility
# build. Keep this separate from ENJ_WEB_{C,CXX}FLAGS because applications may
# replace those variables wholesale on the make command line.
ENJ_WEB_SIMD ?= 0
ifeq ($(ENJ_WEB_SIMD),1)
  ENJ_WEB_SIMD_FLAGS := -msimd128
else
  ENJ_WEB_SIMD_FLAGS :=
endif

# All backends use the same generated Dreamcast asset blobs. The backend only
# changes how those blobs are consumed at runtime.
ifndef ROMBASEPATH
	ROMBASEPATH := $(ENJ_ROMDIR)/$(ENJ_BASENAME)
endif
include ${ENJDIR}texture.mk
include ${ENJDIR}sfx.mk
include ${ENJDIR}fonts.mk
ENJ_ASSETS := $(ENJ_TEXTURES) $(ENJ_SNDFXFILES) $(ENJ_FONTFILES)
ENJ_IPLOGO_SRC ?= ${ENJDIR}docs/img/MR.image.png
ENJ_IPLOGO ?= ${ENJDIR}assets/iplogo.mr
ENJ_MAKEIP ?= $(if $(KOS_BASE),$(KOS_BASE)/utils/makeip/makeip,makeip)
ENJ_DEPFLAGS ?= -MMD -MP -MF $(@:.o=.d)

assets: $(ENJ_ASSETS) $(ENJ_IPLOGO) | $(ROMBASEPATH)

# Keep empty-asset projects valid. Emscripten's file packager and CDI tooling
# both require the configured asset directory to exist even when there is
# nothing to place in it.
$(ROMBASEPATH):
	mkdir -p $@

$(ENJ_IPLOGO): $(ENJ_IPLOGO_SRC)
	@mkdir -p $(dir $@)
	$(ENJ_MAKEIP) -l $< -s $@ -v -f

.DEFAULT_GOAL := all

ifeq ($(ENJ_TARGET),pc-endjinn)
include ${ENJDIR}backends/pc-endjinn/backend.mk

CC ?= clang
CXX ?= clang++
ENJ_CC := $(CC)
ENJ_CXX := $(CXX)

ENJ_HOST_BUILD_DIR ?= build/pc-endjinn
ENJ_HOST_BINDIR ?= build/pc-endjinn
ENJ_HOST_TARGET ?= $(ENJ_HOST_BINDIR)/$(ENJ_BASENAME)

ENJ_HOST_CFLAGS ?= -std=gnu23 -O2 -g -Wall -Wextra \
	-Wno-unused-function -Wno-unused-variable
ENJ_HOST_CXXFLAGS ?= -std=c++23 -O2 -g -Wall -Wextra -pedantic \
	-Wno-c99-extensions -Wno-gnu-anonymous-struct -Wno-nested-anon-types \
	-Wno-missing-field-initializers -Wno-unused-function

ENJ_HOST_CPPFLAGS += \
	-I$(shell pwd)/include \
	-I${ENJDIR}include \
	$(PC_ENDJINN_CPPFLAGS)

ifndef ENJ_CBASEPATH
	ENJ_CBASEPATH := $(abspath $(ENJ_ROMDIR)/$(ENJ_BASENAME))/
endif
include ${ENJDIR}defines.mk

ENJ_HOST_CORE_SRCS ?= $(sort $(wildcard ${ENJDIR}code/*.c))

ENJ_HOST_APP_SRCS ?= $(patsubst ./%,%,$(shell find $(ENJ_CODEDIR) -name '*.c' -not -path "./.git/*"))
ENJ_HOST_CORE_OBJS := $(patsubst ${ENJDIR}%.c,$(ENJ_HOST_BUILD_DIR)/enDjinn/%.o,$(ENJ_HOST_CORE_SRCS))
ENJ_HOST_APP_OBJS := $(patsubst %.c,$(ENJ_HOST_BUILD_DIR)/%.o,$(ENJ_HOST_APP_SRCS))
ENJ_HOST_COMMON_OBJS := $(addprefix $(ENJ_HOST_BUILD_DIR)/enDjinn/backends/host-common/,$(notdir $(ENJ_HOST_COMMON_SRCS:.cpp=.o)))
ENJ_HOST_BACKEND_OBJS := $(addprefix $(ENJ_HOST_BUILD_DIR)/enDjinn/backends/pc-endjinn/,$(notdir $(PC_ENDJINN_PLATFORM_SRCS:.cpp=.o)))
ENJ_HOST_OBJS := $(ENJ_HOST_CORE_OBJS) $(ENJ_HOST_APP_OBJS) \
	$(ENJ_HOST_COMMON_OBJS) $(ENJ_HOST_BACKEND_OBJS) $(ENJ_HOST_EXTRA_OBJS)
ENJ_HOST_DEPS := $(filter %.d,$(ENJ_HOST_OBJS:.o=.d))

-include $(ENJ_HOST_DEPS)

all: pc-endjinn
.DEFAULT: all

pc-endjinn: $(ENJ_HOST_TARGET)
pc-endjinn-objects: $(ENJ_HOST_OBJS) $(ENJ_HOST_EXTRA_DEPS)

$(ENJ_HOST_BUILD_DIR):
	mkdir -p $@

$(ENJ_HOST_BUILD_DIR)/enDjinn/%.o: ${ENJDIR}%.c $(ENJ_MAKEFILE) | $(ENJ_HOST_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(ENJ_CC) $(ENJ_HOST_CFLAGS) $(ENJ_HOST_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_HOST_BUILD_DIR)/%.o: %.c $(ENJ_MAKEFILE) $(ENJ_ASSETS) | $(ENJ_HOST_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(ENJ_CC) $(ENJ_HOST_CFLAGS) $(ENJ_HOST_CPPFLAGS) $(ENJ_HOST_APP_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_HOST_BUILD_DIR)/enDjinn/backends/host-common/%.o: $(ENJ_HOST_COMMON_DIR)/%.cpp $(ENJ_HOST_COMMON_HEADERS) $(PC_ENDJINN_KOS_HEADERS) | $(ENJ_HOST_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(ENJ_CXX) $(ENJ_HOST_CXXFLAGS) $(ENJ_HOST_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_HOST_BUILD_DIR)/enDjinn/backends/pc-endjinn/%.o: $(PC_ENDJINN_BACKEND_DIR)%.cpp $(PC_ENDJINN_BACKEND_HEADERS) $(PC_ENDJINN_KOS_HEADERS) $(PC_ENDJINN_KOS_ABI_CONTRACT) | $(ENJ_HOST_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(ENJ_CXX) $(ENJ_HOST_CXXFLAGS) $(ENJ_HOST_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_HOST_TARGET): $(ENJ_HOST_OBJS) $(ENJ_HOST_EXTRA_DEPS)
	@mkdir -p $(dir $@)
	$(ENJ_CXX) $(ENJ_HOST_CXXFLAGS) $(ENJ_HOST_CPPFLAGS) $(DEFINES) \
		$(ENJ_HOST_OBJS) -o $@ $(PC_ENDJINN_LDFLAGS) $(ENJ_LDFLAGS)

clean:
	rm -rf $(ENJ_HOST_BUILD_DIR)

mrproper: clean
	rm -rf $(ENJ_HOST_BINDIR)
	# Only enDjinn's own output trees: a sweep of . would reach .git (empty
	# refs directories after a gc) and uninitialised submodules.
	-find $(ROMBASEPATH) -depth -type d -empty -delete 2>/dev/null

.PHONY: all assets pc-endjinn pc-endjinn-objects clean mrproper list help info
include ${ENJDIR}info.mk

else ifeq ($(ENJ_TARGET),web-endjinn)
include ${ENJDIR}backends/web-endjinn/backend.mk

ENJ_CBASEPATH ?= /$(ROMBASEPATH)/
OPTLEVEL ?= 2
include ${ENJDIR}defines.mk

ENJ_WEB_CFLAGS ?= -std=gnu23 -O2 -g -Wall -Wextra \
	-Wno-unused-function -Wno-unused-variable
ENJ_WEB_CXXFLAGS ?= -std=c++23 -O2 -g -Wall -Wextra
ENJ_WEB_CPPFLAGS += -I$(shell pwd)/include -I${ENJDIR}include
# Emscripten's packager treats an empty directory as an error. Evaluate this
# lazily at link time, after generated assets have been built.
ENJ_WEB_PRELOAD_FLAGS ?= $(if $(shell find $(ROMBASEPATH) -type f -print -quit 2>/dev/null),--preload-file $(ROMBASEPATH)@/$(ROMBASEPATH),)

ENJ_WEB_CORE_SRCS := $(sort $(wildcard ${ENJDIR}code/*.c))
ENJ_WEB_APP_SRCS := $(patsubst ./%,%,$(shell find $(ENJ_CODEDIR) -name '*.c' -not -path "./.git/*"))
ENJ_WEB_APP_CXX_SRCS := $(patsubst ./%,%,$(shell find $(ENJ_CODEDIR) -name '*.cpp' -not -path "./.git/*"))
ENJ_WEB_CORE_OBJS := $(patsubst ${ENJDIR}%.c,$(ENJ_WEB_BUILD_DIR)/enDjinn/%.o,$(ENJ_WEB_CORE_SRCS))
ENJ_WEB_APP_OBJS := $(patsubst %.c,$(ENJ_WEB_BUILD_DIR)/%.o,$(ENJ_WEB_APP_SRCS))
ENJ_WEB_APP_CXX_OBJS := $(patsubst %.cpp,$(ENJ_WEB_BUILD_DIR)/%.o,$(ENJ_WEB_APP_CXX_SRCS))
ENJ_WEB_COMMON_OBJS := $(addprefix $(ENJ_WEB_BUILD_DIR)/enDjinn/backends/host-common/,$(notdir $(ENJ_HOST_COMMON_SRCS:.cpp=.o)))
ENJ_WEB_BACKEND_OBJS := $(addprefix $(ENJ_WEB_BUILD_DIR)/enDjinn/backends/web-endjinn/,$(notdir $(WEB_ENDJINN_PLATFORM_SRCS:.cpp=.o)))
ENJ_WEB_OBJS := $(ENJ_WEB_CORE_OBJS) $(ENJ_WEB_APP_OBJS) $(ENJ_WEB_APP_CXX_OBJS) \
	$(ENJ_WEB_COMMON_OBJS) $(ENJ_WEB_BACKEND_OBJS) $(ENJ_WEB_EXTRA_OBJS)
ENJ_WEB_DEPS := $(filter %.d,$(ENJ_WEB_OBJS:.o=.d))

-include $(ENJ_WEB_DEPS)

all: web-endjinn
.DEFAULT: all

web-endjinn: $(ENJ_WEB_TARGET)
web-endjinn-objects: $(ENJ_WEB_OBJS)

$(ENJ_WEB_BUILD_DIR):
	mkdir -p $@

$(ENJ_WEB_BUILD_DIR)/enDjinn/%.o: ${ENJDIR}%.c $(ENJ_MAKEFILE) | $(ENJ_WEB_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(EMCC) $(ENJ_WEB_CFLAGS) $(ENJ_WEB_SIMD_FLAGS) $(ENJ_WEB_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_WEB_BUILD_DIR)/%.o: %.c $(ENJ_MAKEFILE) $(ENJ_ASSETS) | $(ENJ_WEB_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(EMCC) $(ENJ_WEB_CFLAGS) $(ENJ_WEB_SIMD_FLAGS) $(ENJ_WEB_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_WEB_BUILD_DIR)/%.o: %.cpp $(ENJ_MAKEFILE) $(ENJ_ASSETS) | $(ENJ_WEB_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(EMXX) $(ENJ_WEB_CXXFLAGS) $(ENJ_WEB_SIMD_FLAGS) $(ENJ_WEB_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_WEB_BUILD_DIR)/enDjinn/backends/host-common/%.o: $(ENJ_HOST_COMMON_DIR)/%.cpp $(ENJ_HOST_COMMON_HEADERS) | $(ENJ_WEB_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(EMXX) $(ENJ_WEB_CXXFLAGS) $(ENJ_WEB_SIMD_FLAGS) $(ENJ_WEB_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_WEB_BUILD_DIR)/enDjinn/backends/web-endjinn/%.o: ${ENJDIR}backends/web-endjinn/%.cpp | $(ENJ_WEB_BUILD_DIR)
	@mkdir -p $(dir $@)
	$(EMXX) $(ENJ_WEB_CXXFLAGS) $(ENJ_WEB_SIMD_FLAGS) $(ENJ_WEB_CPPFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_WEB_TARGET): $(ENJ_WEB_OBJS) $(ENJ_ASSETS) $(ENJ_WEB_EXTRA_DEPS) | $(ROMBASEPATH)
	@mkdir -p $(dir $@)
	$(EMXX) $(ENJ_WEB_CXXFLAGS) $(ENJ_WEB_SIMD_FLAGS) $(ENJ_WEB_CPPFLAGS) $(DEFINES) \
		$(ENJ_WEB_OBJS) -o $@ $(ENJ_WEB_LDFLAGS) $(ENJ_LDFLAGS) $(ENJ_WEB_PRELOAD_FLAGS)

clean:
	rm -rf $(ENJ_WEB_BUILD_DIR)

mrproper: clean

.PHONY: all assets web-endjinn web-endjinn-objects clean mrproper list help info
include ${ENJDIR}info.mk

else ifeq ($(ENJ_TARGET),dreamcast)
include $(KOS_BASE)/Makefile.rules

ifndef OBJS  # this allows OBJS to be be started in local.cfg.mk
	OBJS :=
endif

OBJS += $(shell find ${ENJ_CODEDIR} -name '*.c' -not -path "./.git/*" |sed -e 's,\.\(.*\).c,$(ENJ_BUILDDIR)\1.o,g')

# A program that uses AICAflow sets ENJ_AICAFLOW_DIR to its AICAflow
# checkout, with driver/splash and driver/sh4 built: the splash's AICAflow
# sound (addons/aicaflow, <enDjinn/enj_splash_aicaflow.h>) is built in, with
# AICAflow's headers, and its splash and host libraries are linked.
ifneq ($(ENJ_AICAFLOW_DIR),)
OBJS += $(patsubst ${ENJDIR}%.c,$(ENJ_BUILDDIR)/enDjinn/%.o,$(sort $(wildcard ${ENJDIR}addons/aicaflow/*.c)))
ENJ_INCLUDES += -I$(ENJ_AICAFLOW_DIR)/driver/splash/include -I$(ENJ_AICAFLOW_DIR)/driver/sh4/include \
	-I$(ENJ_AICAFLOW_DIR)/driver/include -I$(ENJ_AICAFLOW_DIR)/driver/format/include
ENJ_LDLIBS += $(ENJ_AICAFLOW_DIR)/driver/splash/libaicaflow_splash.a $(ENJ_AICAFLOW_DIR)/driver/sh4/libaicaflow_host.a
endif

# The enDjinn runtime goes into a static library that is linked after the
# application, so an application only gets the modules it references (and the
# modules those reference). gcc-ar adds the LTO symbol index that -flto
# objects need.
ENJ_AR ?= $(if $(KOS_AR),$(KOS_AR),sh-elf-gcc-ar)
ENJ_LIB := $(ENJ_BUILDDIR)/enDjinn/libenDjinn.a
ENJ_LIB_OBJS := $(patsubst ${ENJDIR}%.c,$(ENJ_BUILDDIR)/enDjinn/%.o,$(sort $(shell find ${ENJDIR}code/ -name '*.c')))

include ${ENJDIR}defines.mk
ENJ_DREAMCAST_DEPS := $(OBJS:.o=.d) $(ENJ_LIB_OBJS:.o=.d)

-include $(ENJ_DREAMCAST_DEPS)

all: $(ENJ_BINDIR)/$(ENJ_BASENAME).elf
.DEFAULT: all

$(ENJ_BUILDDIR)/enDjinn/%.o: ${ENJDIR}%.c $(ENJ_MAKEFILE)
	@mkdir -p $(shell dirname $@)
	@echo "Building $@ from $<..."
	@$(ENJ_CC) $(ENJ_INCLUDES) $(ENJ_CFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_BUILDDIR)/%.o: %.c $(ENJ_MAKEFILE) $(ENJ_ASSETS)
	@mkdir -p $(shell dirname $@)
	@echo "Building $@ from $<..."
	$(ENJ_CC) $(ENJ_INCLUDES) $(ENJ_CFLAGS) $(DEFINES) $(ENJ_DEPFLAGS) -c $< -o $@

$(ENJ_LIB): $(ENJ_LIB_OBJS)
	@echo "Archiving $@..."
	@rm -f $@
	@$(ENJ_AR) rcs $@ $^

# ENJ_LIB follows ENJ_LDLIBS so that a project library can call enDjinn too.
$(ENJ_BINDIR)/${ENJ_BASENAME}.elf: $(OBJS) $(ENJ_LIB)
	@mkdir -p $(shell dirname $@)
	@echo "Linking $@..."
	$(ENJ_CC) $(ENJ_INCLUDES) $(KOS_CFLAGS) $(DEFINES) -o $@ $(OBJS) $(ENJ_LDLIBS) $(ENJ_LIB) $(ENJ_LDFLAGS)

$(ENJ_BINDIR)/${ENJ_BASENAME}.cdi: $(ENJ_BINDIR)/${ENJ_BASENAME}.elf $(ENJ_IPLOGO) | $(ROMBASEPATH)
	mkdcdisc \
	--name ${ENJ_BASENAME} \
	--elf $< \
	--directory ${ENJ_ROMDIR}/ \
	--release $(shell date  +"%Y%m%d" ) \
	--serial "ENJ01" \
	--output $@ \
	-v 3 \
	--image $(ENJ_IPLOGO) \
	--no-padding

$(ENJ_BINDIR)/${ENJ_BASENAME}.bin: $(ENJ_BINDIR)/${ENJ_BASENAME}.elf
	@echo "Creating binary $@ from $<..."
	sh-elf-objcopy -O binary $< $@

clean:
	@rm -rf $(ENJ_BINDIR)/* $(ENJ_BUILDDIR)

mrproper: clean
	rm -rf $(ENJ_BINDIR)/$(ENJ_BASENAME).elf $(ENJ_BINDIR)/$(ENJ_BASENAME).cdi $(ENJ_BINDIR)/$(ENJ_BASENAME).bin
	rm -rf $(ENJ_TEXTURES) $(ENJ_SNDFXFILES)  $(addsuffix .pal,$(ENJ_TEXTURES)) $(ENJ_FONTFILES)
	rm -f ${FONTMACHINE}
	# Only enDjinn's own output trees: a sweep of . would reach .git (empty
	# refs directories after a gc) and uninitialised submodules.
	-find $(ROMBASEPATH) $(ENJ_BINDIR) -depth -type d -empty -delete 2>/dev/null

.PRECIOUS: $(ENJ_ASSETS) $(ENJ_IPLOGO)
.PHONY: all assets clean mrproper list help info
include ${ENJDIR}info.mk
else
$(error Unknown ENJ_TARGET '$(ENJ_TARGET)'; use dreamcast, pc-endjinn, or web-endjinn)
endif
