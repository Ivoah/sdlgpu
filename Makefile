.PHONY: all pc clean
.SECONDARY:

CC := cc
CPP := c++

EXE := sdlgpu

LIBS := sdl3 glm

COMMON_CLFAGS += -MP -MMD

CFLAGS += $(COMMON_CLFAGS) $(shell pkg-config --cflags $(LIBS)) -g -fsanitize=address -fno-omit-frame-pointer
CPPFLAGS += $(COMMON_CLFAGS) $(shell pkg-config --cflags $(LIBS)) -g -fsanitize=address -fno-omit-frame-pointer -std=c++23
LDFLAGS += $(shell pkg-config --libs $(LIBS)) -g -fsanitize=address -fno-omit-frame-pointer

C_SOURCES := $(wildcard src/*.c)
CPP_SOURCES := $(wildcard src/*.cpp)
SHADER_SOURCES := $(wildcard shaders/*.hlsl)

OBJS := $(addprefix pc_build/, $(C_SOURCES:src/%.c=%.o)) $(addprefix pc_build/, $(CPP_SOURCES:src/%.cpp=%.o))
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

pc_build/%.o: src/%.c | pc_build
	$(CC) -c $(CFLAGS) -o $@ $<

pc_build/%.o: src/%.cpp | pc_build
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
