.PHONY: all pc clean
.SECONDARY:

CC := cc
CPP := c++

EXE := sdlgpu

LIBS := sdl3 glm

COMMON_CLFAGS += -MP -MMD -Itinyobjloader/src -Itinygltf/

CFLAGS += $(COMMON_CLFAGS) $(shell PKG_CONFIG_PATH=/usr/local/lib/pkgconfig pkg-config --cflags $(LIBS)) -g -fsanitize=address -fno-omit-frame-pointer
CPPFLAGS += $(COMMON_CLFAGS) $(shell PKG_CONFIG_PATH=/usr/local/lib/pkgconfig pkg-config --cflags $(LIBS)) -g -fsanitize=address -fno-omit-frame-pointer -std=c++23
LDFLAGS += $(shell PKG_CONFIG_PATH=/usr/local/lib/pkgconfig pkg-config --libs $(LIBS)) -g -fsanitize=address -fno-omit-frame-pointer

C_SOURCES := $(wildcard src/*.c) \
	tinyobjloader/src/tiny_obj_c.c \
	tinyobjloader/src/tobj_tess.c \
	tinygltf/tiny_gltf_v3.c
CPP_SOURCES := $(wildcard src/*.cpp)
SHADER_SOURCES := $(wildcard shaders/*.hlsl)

OBJS := $(addprefix pc_build/, $(C_SOURCES:%.c=%.o) $(CPP_SOURCES:%.cpp=%.o))
SPV_SHADERS := $(addprefix compiledShaders/, $(SHADER_SOURCES:shaders/%.hlsl=%.spv))
DXIL_SHADERS := $(addprefix compiledShaders/, $(SHADER_SOURCES:shaders/%.hlsl=%.dxil))
MSL_SHADERS := $(addprefix compiledShaders/, $(SHADER_SOURCES:shaders/%.hlsl=%.msl))

DEPS = $(OBJS:.o=.d)

all: pc
pc: $(EXE)

%_build:
	mkdir -p $@

compiledShaders:
	mkdir -p $@

$(EXE): $(OBJS) $(SPV_SHADERS) $(DXIL_SHADERS) $(MSL_SHADERS)
	$(CPP) $(OBJS) $(LDFLAGS) -o $@

pc_build/%.o: %.c | pc_build
	mkdir -p $(dir $@)
	$(CC) -c $(CFLAGS) -o $@ $<

pc_build/%.o: %.cpp | pc_build
	mkdir -p $(dir $@)
	$(CPP) -c $(CPPFLAGS) -o $@ $<

compiledShaders/%.spv: shaders/%.hlsl | compiledShaders
	SDL3_shadercross/bin/shadercross $< -o $@

compiledShaders/%.dxil: shaders/%.hlsl | compiledShaders
	SDL3_shadercross/bin/shadercross $< -o $@

compiledShaders/%.msl: shaders/%.hlsl | compiledShaders
	SDL3_shadercross/bin/shadercross $< -o $@

clean:
	rm -rf $(EXE) *_build compiledShaders

-include $(DEPS)
