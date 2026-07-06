# ============================================================
#  Xi - app assembleur x86-64 pour NumWorks (.nwa)
#  Makefile corrige :
#   - nwlink moderne (0.0.19) + eadk-cflags-device
#   - UN seul fichier source : src/main.cpp (le programme Xi)
#   - C++17, sans exceptions (contrainte du moule embarque)
#   - produit final : target/xi.nwa
# ============================================================

Q ?= @
CC = arm-none-eabi-gcc
CXX = arm-none-eabi-g++
BUILD_DIR = target
NWLINK = npx --yes -- nwlink@0.0.19

CPPFLAGS = -std=c++17 -fno-exceptions -fno-rtti
CPPFLAGS += -Os -Wall
CPPFLAGS += -fdata-sections -ffunction-sections
CPPFLAGS += $(shell $(NWLINK) eadk-cflags-device)

LDFLAGS = -Wl,--relocatable
LDFLAGS += -nostartfiles
LDFLAGS += -Wl,-e,main
LDFLAGS += -Wl,-u,eadk_app_name -Wl,-u,eadk_app_icon -Wl,-u,eadk_api_level
LDFLAGS += -Wl,--gc-sections

.PHONY: build
build: $(BUILD_DIR)/xi.nwa

$(BUILD_DIR)/xi.nwa: $(BUILD_DIR)/main.o $(BUILD_DIR)/icon.o
	@echo "LD      $@"
	$(Q) $(CC) $(CPPFLAGS) $(LDFLAGS) $^ -o $@

$(BUILD_DIR)/main.o: src/main.cpp | $(BUILD_DIR)
	@echo "CXX     $<"
	$(Q) $(CXX) $(CPPFLAGS) -c $< -o $@

$(BUILD_DIR)/icon.o: src/icon.png | $(BUILD_DIR)
	@echo "ICON    $<"
	$(Q) $(NWLINK) png-icon-o $< $@

$(BUILD_DIR):
	$(Q) mkdir -p $@

.PHONY: clean
clean:
	$(Q) rm -rf $(BUILD_DIR)
