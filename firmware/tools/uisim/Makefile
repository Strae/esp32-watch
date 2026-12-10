# Host simulator of the real LVGL UI (pet_ui*.c). See README.md.
#   make            -> build/uisim (LVGL compiled once into build/liblvgl.a)
#   make shots      -> runs scripts/smoke.txt into out/
#   make run        -> interactive window
#   make clean      -> removes build/ (LVGL included); make clean-app keeps liblvgl.a
CC ?= cc
ROOT := ../..
# fork: without ESP-IDF the LVGL 9.3.0 copy in third_party/ is used (see README.md)
LVGL_DIR ?= $(firstword $(wildcard $(ROOT)/managed_components/lvgl__lvgl/lvgl.h) $(wildcard third_party/lvgl-9.3.0/lvgl.h))
LVGL_DIR := $(patsubst %/,%,$(dir $(LVGL_DIR)))
BUILD := build
JOBS ?= $(shell sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)

ifeq ($(wildcard $(LVGL_DIR)/lvgl.h),)
$(error LVGL not found: run idf.py reconfigure once in the repo root, or extract LVGL 9.3.0 into third_party/lvgl-9.3.0)
endif

# fork: without sdl2-config it builds with nosdl/SDL.h (`make shots` only, no window or audio)
ifneq ($(shell command -v sdl2-config 2>/dev/null),)
SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS := $(shell sdl2-config --libs)
else
SDL_CFLAGS := -Inosdl
SDL_LIBS :=
endif

# ---- LVGL (warnings off: not our code) ----
LVGL_SRC := $(shell find $(LVGL_DIR)/src -name '*.c')
LVGL_OBJ := $(patsubst $(LVGL_DIR)/%.c,$(BUILD)/lvgl/%.o,$(LVGL_SRC))
LVGL_CFLAGS := -std=gnu99 -O2 -w -DLV_CONF_INCLUDE_SIMPLE -I. -I$(LVGL_DIR)

# ---- app sources (wildcards: new files are picked up) ----
CORE_SRC := $(wildcard $(ROOT)/components/pet_core/*.c) $(wildcard $(ROOT)/components/pet_render/*.c) $(wildcard $(ROOT)/components/pet_game/*.c) \
            $(wildcard $(ROOT)/components/pet_sound/*.c)
UI_SRC := $(wildcard $(ROOT)/components/pet_app/pet_ui*.c) $(ROOT)/components/pet_app/pet_i18n.c $(wildcard $(ROOT)/components/pet_app/fonts/*.c)
PNG_SRC := $(ROOT)/tools/sim/png.c
CORE_OBJ := $(patsubst $(ROOT)/%.c,$(BUILD)/app/%.o,$(CORE_SRC) $(PNG_SRC))
UI_OBJ := $(patsubst $(ROOT)/%.c,$(BUILD)/app/%.o,$(UI_SRC))
SIM_OBJ := $(BUILD)/uisim.o

INC := -Ishim -I. -I$(LVGL_DIR) -I$(ROOT)/components/pet_core/include -I$(ROOT)/components/pet_render/include \
       -I$(ROOT)/components/pet_game/include -I$(ROOT)/components/pet_sound/include \
       -I$(ROOT)/components/pet_app -I$(ROOT)/components/pet_app/include -I$(ROOT)/tools/sim \
       -I$(ROOT)/components/maze_game/include
COMMON := -O1 -g -Wall -MMD -MP -DLV_CONF_INCLUDE_SIMPLE $(INC)
# pet_core/pet_render are C99 by contract; the UI builds like the firmware (gnu17).
CORE_CFLAGS := -std=c99 -Wextra $(COMMON)
UI_CFLAGS := -std=gnu17 $(COMMON) -Wno-unused-parameter

.PHONY: all lvgl shots life run mock clean clean-app
all:
	@$(MAKE) --no-print-directory -j$(JOBS) $(BUILD)/uisim

lvgl:
	@$(MAKE) --no-print-directory -j$(JOBS) $(BUILD)/liblvgl.a

$(BUILD)/uisim: $(SIM_OBJ) $(UI_OBJ) $(CORE_OBJ) $(BUILD)/liblvgl.a
	$(CC) -g $^ $(SDL_LIBS) -lm -o $@

$(BUILD)/liblvgl.a: $(LVGL_OBJ)
	@rm -f $@
	@ar rcs $@ $^
	@echo "LVGL: $(words $(LVGL_OBJ)) objects -> $@"

$(BUILD)/lvgl/%.o: $(LVGL_DIR)/%.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(LVGL_CFLAGS) -c $< -o $@

$(CORE_OBJ): $(BUILD)/app/%.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -c $< -o $@

$(UI_OBJ): $(BUILD)/app/%.o: $(ROOT)/%.c lv_conf.h
	@mkdir -p $(dir $@)
	$(CC) $(UI_CFLAGS) -c $< -o $@

$(SIM_OBJ): uisim.c lv_conf.h
	@mkdir -p $(dir $@)
	$(CC) $(UI_CFLAGS) $(SDL_CFLAGS) -DUISIM_DIR='"$(CURDIR)"' -c $< -o $@

# Maquetas de estética (mock/mock.c): LVGL real + pet_render + tipografías candidatas.
MOCK_SRC := mock/mock.c $(wildcard mock/fonts/*.c) \
            $(wildcard $(ROOT)/components/pet_render/*.c) $(PNG_SRC)
$(BUILD)/mock: $(MOCK_SRC) $(BUILD)/liblvgl.a
	$(CC) -std=gnu17 -O1 -w -DLV_CONF_INCLUDE_SIMPLE $(INC) -I$(ROOT)/components/pet_app $(MOCK_SRC) $(BUILD)/liblvgl.a -lm -o $@

mock: lvgl
	@$(MAKE) --no-print-directory $(BUILD)/mock
	@mkdir -p out/mock
	$(BUILD)/mock out/mock

shots: all
	@mkdir -p out
	$(BUILD)/uisim script scripts/smoke.txt out

# fork: life cycle (critical, grace, death, memory, diary, new egg) -> out/life/
life: all
	@mkdir -p out/life
	$(BUILD)/uisim script scripts/life.txt out/life

run: all
	$(BUILD)/uisim run

clean:
	rm -rf $(BUILD)

clean-app:
	rm -rf $(BUILD)/app $(BUILD)/uisim.o $(BUILD)/uisim

-include $(UI_OBJ:.o=.d) $(CORE_OBJ:.o=.d) $(SIM_OBJ:.o=.d)
