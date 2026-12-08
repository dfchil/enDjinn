# The on/off switches are off when unset, empty or 0, and on otherwise.
ifneq ($(filter-out 0,$(strip $(RELEASEBUILD))),)
	DEFINES += -DRELEASEBUILD
	ifeq ($(ENJ_TARGET),dreamcast)
		ENJ_LDFLAGS += -s
	else ifeq ($(ENJ_TARGET),pc-endjinn)
		ENJ_LDFLAGS += -Wl,-S
	else ifeq ($(ENJ_TARGET),web-endjinn)
		ENJ_LDFLAGS += -g0
	endif
else
	DEFINES += -g
endif

ifdef OPTLEVEL
	DEFINES += -O${OPTLEVEL}
else
	DEFINES += -O${ENJ_DEFAULT_OPTLEVEL}
	OPTLEVEL=${ENJ_DEFAULT_OPTLEVEL}
endif

ifdef ENJ_SHOWFRAMETIMES
	DEFINES += -DENJ_SHOWFRAMETIMES=${ENJ_SHOWFRAMETIMES}
endif

ifneq ($(filter-out 0,$(strip $(ENJ_RENDER_ITEM_HOOKS))),)
	DEFINES += -DENJ_RENDER_ITEM_HOOKS=1
endif

ifdef ENJ_FRAME_RATE
	DEFINES += -DENJ_FRAME_RATE=${ENJ_FRAME_RATE}
endif

ifdef ENJ_CBASEPATH
	DEFINES += -DENJ_CBASEPATH="\"${ENJ_CBASEPATH}\""
else
	DEFINES += -DENJ_CBASEPATH="\"/cd/${ENJ_BASENAME}/\""
endif
	
ifneq ($(filter-out 0,$(strip $(ENJ_DBG_PRINT))),)
	DEFINES += -DENJ_DBG_PRINT
endif

ifneq ($(filter-out 0,$(strip $(ENJ_DBG_GDB))),)
	DEFINES += -DENJ_DBG_GDB
endif

ifdef ENJ_FSAA
	DEFINES += -DENJ_FSAA=${ENJ_FSAA}
endif

ifneq ($(filter-out 0,$(strip $(ENJ_DCTRACE))),)
DEFINES += -finstrument-functions -DENJ_p
OBJS += $(ENJ_BUILDDIR)/enDjinn/profilers/dcprofiler.o
endif 

ifneq ($(filter-out 0,$(strip $(ENJ_DCPROF))),)
DEFINES += -DENJ_DCPROF
OBJS += $(ENJ_BUILDDIR)/enDjinn/profilers/dcprof/profiler.o
endif

ifneq ($(filter-out 0,$(strip $(ENJ_DEBUG_MENU))),)
	DEFINES += -DENJ_DEBUG_MENU=1
	# The menu draws with the quick font.
	ENJ_INJECT_QFONT := 1
endif

ifneq ($(filter-out 0,$(strip $(ENJ_INJECT_QFONT))),)
	DEFINES += -DENJ_INJECT_QFONT=1
endif
