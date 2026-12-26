.SUFFIXES:

ifneq ($(shell command -v cygpath 2>/dev/null),)
CURDIR := $(subst \,/,$(shell cygpath -d "$(CURDIR)" 2>/dev/null))
endif

ifeq ($(strip $(DEVKITARM)),)
$(error "Set DEVKITARM to your devkitARM directory")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

rwildcard = $(foreach d,$(wildcard $1*),$(filter $(subst *,%,$2),$d) $(call rwildcard,$d/,$2))
unique = $(foreach _,$1,$(if $(filter $_,${seen}),,$(eval seen += $_))) ${seen}

TARGET := yandex-music-3ds
BUILD := build
SOURCES := source
INCLUDES := include
ROMFS := romfs

APP_TITLE := Yandex Music 3DS
APP_DESCRIPTION := Unofficial Yandex Music client
APP_AUTHOR := mobik228
PRODUCT_CODE := CTR-YM3D
UNIQUE_ID := 0xEA63D

ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS := -Wall -Wextra -Os -mword-relocations -fomit-frame-pointer \
	-ffunction-sections -fdata-sections $(ARCH)
CFLAGS += $(INCLUDE) -DARM11 -D__3DS__ -DCURL_STATICLIB
CXXFLAGS := $(CFLAGS) -fno-exceptions -std=gnu++17
ASFLAGS := $(ARCH)
LDFLAGS := -specs=3dsx.specs $(ARCH) -Wl,--gc-sections,-Map,$(TARGET).map

LIBS := -lmpg123 -lopendsp -lcurl -ljpeg -lmbedtls -lmbedx509 -lmbedcrypto -lz \
	-lcitro2d -lcitro3d -lctru -lm
LIBDIRS_DEVKITPRO := libctru portlibs/3ds

export LD := $(CXX)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT := $(CURDIR)/$(TARGET)
export TOPDIR := $(CURDIR)
export VPATH := $(CURDIR)/$(SOURCES)
export DEPSDIR := $(CURDIR)/$(BUILD)

CFILES := $(patsubst $(SOURCES)/%,%,$(call rwildcard,$(SOURCES),*.c))
CPPFILES := $(patsubst $(SOURCES)/%,%,$(call rwildcard,$(SOURCES),*.cpp))
SFILES := $(patsubst $(SOURCES)/%,%,$(call rwildcard,$(SOURCES),*.s))

export OFILES_SOURCES := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OBJDIRS := $(call unique,$(patsubst %,$(BUILD)/%,$(dir $(OFILES_SOURCES))))
export OFILES := $(OFILES_SOURCES)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
	$(foreach dir,$(LIBDIRS_DEVKITPRO),-I$(DEVKITPRO)/$(dir)/include) \
	-I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS_DEVKITPRO),-L$(DEVKITPRO)/$(dir)/lib)
export _3DSXDEPS := $(if $(NO_SMDH),,$(OUTPUT).smdh)

ifeq ($(strip $(NO_SMDH)),)
export _3DSXFLAGS += --smdh=$(CURDIR)/$(TARGET).smdh
endif
ifneq ($(strip $(ROMFS)),)
export _3DSXFLAGS += --romfs=$(CURDIR)/$(ROMFS)
endif

.PHONY: $(BUILD) clean all

all: $(BUILD) $(OBJDIRS)
	@$(MAKE) --no-print-directory -C $(BUILD) -f "$(CURDIR)/Makefile"

$(BUILD):
	@mkdir -p $@

$(OBJDIRS):
	@mkdir -p $@

clean:
	@rm -fr $(BUILD) $(TARGET).3dsx $(TARGET).smdh $(TARGET).elf $(TARGET).map

else

.PHONY: all
all: $(OUTPUT).3dsx

$(OUTPUT).3dsx: $(OUTPUT).elf $(_3DSXDEPS)
$(OUTPUT).elf: $(OFILES)

-include $(DEPSDIR)/*.d

endif
