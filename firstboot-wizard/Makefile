VERSION := 0.4

CC      ?= aarch64-linux-gnu-gcc
ifeq ($(origin CC),default)
CC      := aarch64-linux-gnu-gcc
endif
CFLAGS  ?= -O2
CFLAGS  += -Wall -I. -Ilvgl -Isrc -DLV_CONF_INCLUDE_SIMPLE
LDFLAGS ?=
LDLIBS  += -lm

MACHINE := $(shell $(CC) -dumpmachine)
BUILD   := build/$(MACHINE)
TARGET  := $(BUILD)/firstboot-wizard

LVGL_SRCS := $(shell find lvgl/src -name '*.c')
APP_SRCS  := $(wildcard src/*.c) $(wildcard assets/*.c)
OBJS      := $(patsubst %.c,$(BUILD)/%.o,$(LVGL_SRCS) $(APP_SRCS))

all: $(TARGET)

$(TARGET): $(OBJS)
	@echo "  LD  $@"
	@$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/lvgl/%.o: lvgl/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(filter-out -Wall,$(CFLAGS)) -w -c $< -o $@

$(BUILD)/src/main.o: src/main.c lv_conf.h $(wildcard src/*.h) Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DVERSION='"$(VERSION)"' -c $< -o $@

$(BUILD)/%.o: %.c lv_conf.h $(wildcard src/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

test:
	$(MAKE) CC=gcc
	tests/run-tests.sh

clean:
	rm -rf build

.PHONY: all clean test
