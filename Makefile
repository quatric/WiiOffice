# Build one app:  make APP=word|excel|ppt     Build all three:  make suite
.SUFFIXES:
ifeq ($(strip $(DEVKITPPC)),)
$(error "Please set DEVKITPPC (export DEVKITPPC=/opt/devkitpro/devkitPPC)")
endif
include $(DEVKITPPC)/wii_rules

APP ?= word
ifeq ($(APP),word)
TARGET := WiiWord
else ifeq ($(APP),excel)
TARGET := WiiExcel
else ifeq ($(APP),ppt)
TARGET := WiiPoint
else ifeq ($(APP),suite)
TARGET := WiiOffice
else
$(error APP must be word, excel, ppt or suite)
endif

# libogc2 (required by libwiiupdate)
LIBOGC_INC := $(DEVKITPRO)/libogc2/wii/include
LIBOGC_LIB := $(DEVKITPRO)/libogc2/wii/lib
PORTLIBS   := $(DEVKITPRO)/portlibs/ppc

BUILD  := build/$(APP)
V      := $(CURDIR)/vendor
ifeq ($(APP),suite)
APPINC := -DSUITE -Isrc/word -Isrc/excel -Isrc/ppt
SRCDIRS := common word excel ppt suite
else
APPINC := -Isrc/$(APP)
SRCDIRS := common $(APP)
endif
CFLAGS := -g -O2 -Wall $(MACHDEP) -MMD -MP -Isrc/common $(APPINC) \
          -I$(V)/libwiiinput/include -I$(V)/libwiiosk/include -I$(V)/libwiiupdate/include \
          -I$(LIBOGC_INC) -I$(PORTLIBS)/include -I$(PORTLIBS)/include/freetype2
LDFLAGS := -g $(MACHDEP) -Wl,-Map,$(BUILD)/$(TARGET).map
LIBS := -L$(V)/libwiiupdate/lib -L$(V)/libwiiosk/lib -L$(V)/libwiiinput/lib -L$(LIBOGC_LIB) -L$(PORTLIBS)/lib \
        -lwiiupdate -lwiiosk -linput-wii -lgrrlib -lpngu -lfreetype -lbrotlidec -lbrotlicommon -lexpat -ljpeg -lpng -lz -lbz2 \
        -lfat -lwiikeyboard -lwiiuse -lbte -logc -lm
SRCS   := $(foreach d,$(SRCDIRS),$(wildcard src/$(d)/*.c))
OFILES := $(patsubst src/%.c,$(BUILD)/%.o,$(SRCS))

.PHONY: all clean package suite bundle libs
all: $(TARGET).dol

$(TARGET).dol: $(BUILD)/$(TARGET).elf
	@elf2dol $< $@
$(BUILD)/$(TARGET).elf: $(OFILES)
	@$(CC) $(OFILES) $(LDFLAGS) $(LIBS) -o $@
$(BUILD)/%.o: src/%.c
	@mkdir -p $(dir $@)
	@echo $(notdir $<)
	@$(CC) $(CFLAGS) -c $< -o $@
# a changed header rebuilds everything that includes it
-include $(OFILES:.o=.d)

# Homebrew Channel layout
package: $(TARGET).dol
	@rm -rf dist/apps/$(TARGET) && mkdir -p dist/apps/$(TARGET)/fonts
	@cp $(TARGET).dol dist/apps/$(TARGET)/boot.dol
	@cp meta/$(TARGET).xml dist/apps/$(TARGET)/meta.xml
	@cp meta/icon.png dist/apps/$(TARGET)/icon.png
	@cp fonts/*.ttf dist/apps/$(TARGET)/fonts/
	@cp assets/words.txt dist/apps/$(TARGET)/words.txt

bundle:
	@$(MAKE) --no-print-directory APP=suite package
suite:
	@for a in word excel ppt; do $(MAKE) --no-print-directory APP=$$a package || exit 1; done
clean:
	@rm -rf build *.dol dist

libs:
	@$(MAKE) -C vendor/libwiiinput LIBOGC=$(DEVKITPRO)/libogc2/wii
	@$(MAKE) -C vendor/libwiiosk LIBOGC_INC=$(LIBOGC_INC)
	@$(MAKE) -C vendor/libwiiupdate
