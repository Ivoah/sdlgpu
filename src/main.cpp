#include <SDL3/SDL.h>
#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>
#include <string>
#include <filesystem>
#include <array>
#include <span>

#define NULL_CHECK(pointer, message) \
  if ((pointer) == nullptr) { \
    SDL_Log("%s: %s", (message), SDL_GetError()); \
    return SDL_APP_FAILURE; \
  }

#define FALSE_CHECK(value, message) \
  if (!(value)) { \
    SDL_Log("%s: %s", (message), SDL_GetError()); \
    return SDL_APP_FAILURE; \
  }

struct Vertex {
  float x, y, z;
  Uint8 r, g, b, a;
};

struct MyAppState {
	SDL_Window* window = nullptr;
  SDL_GPUDevice* gpuDevice = nullptr;
  SDL_GPUGraphicsPipeline* pipeline = nullptr;
  SDL_GPUBuffer* vertexBuffer = nullptr;
  Uint32 numVertices = 0;
};

SDL_GPUShader* LoadShader(SDL_GPUDevice* device, const std::string& shaderFilename) {
  SDL_GPUShaderStage stage;
  if (shaderFilename.contains(".vert")) stage = SDL_GPU_SHADERSTAGE_VERTEX;
  else if (shaderFilename.contains(".frag")) stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
  else {
    SDL_Log("Couldn't deduce shader stage from file name: %s", shaderFilename.c_str());
    return nullptr;
  }

  std::filesystem::path fullPath = std::filesystem::path(SDL_GetBasePath()) / "compiledShaders";
  SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_INVALID;
  const char* entrypoint;

  SDL_GPUShaderFormat backendFormats = SDL_GetGPUShaderFormats(device);
  if (backendFormats & SDL_GPU_SHADERFORMAT_SPIRV) {
    fullPath /= shaderFilename + ".spv";
    format = SDL_GPU_SHADERFORMAT_SPIRV;
    entrypoint = "main";
  } else if (backendFormats & SDL_GPU_SHADERFORMAT_DXIL) {
    fullPath /= shaderFilename + ".dxil";
    format = SDL_GPU_SHADERFORMAT_DXIL;
    entrypoint = "main";
  } else if (backendFormats & SDL_GPU_SHADERFORMAT_MSL) {
    fullPath /= shaderFilename + ".msl";
    format = SDL_GPU_SHADERFORMAT_MSL;
    entrypoint = "main0";
  } else {
    SDL_Log("Couldn't find a supported shader format for backend %s!", SDL_GetGPUDeviceDriver(device));
    return nullptr;
  }

  size_t fileSize;
  void* code = SDL_LoadFile(fullPath.string().c_str(), &fileSize);
  if (code == nullptr) {
    SDL_Log("Couldn't load shader file from disk!\n\t%s", SDL_GetError());
    return nullptr;
  }

  SDL_GPUShaderCreateInfo shaderInfo = SDL_GPUShaderCreateInfo {
    .code_size = fileSize,
    .code = static_cast<Uint8*>(code),
    .entrypoint = entrypoint,
    .format = format,
    .stage = stage
  };
  SDL_GPUShader* shader = SDL_CreateGPUShader(device, &shaderInfo);

  SDL_free(code);

  if (shader == nullptr) {
    SDL_Log("Couldn't create shader from file %s: %s", fullPath.c_str(), SDL_GetError());
    return nullptr;
  }

  return shader;
}

SDL_GPUGraphicsPipeline* CreatePipeline(MyAppState* myAppState) {
  SDL_GPUShader* vertexShader = LoadShader(myAppState->gpuDevice, "OnlyPosition.vert");
  if (vertexShader == nullptr) {
    SDL_Log("Couldn't create vertex shader!");
    return nullptr;
  }

  SDL_GPUShader* fragmentShader = LoadShader(myAppState->gpuDevice, "SolidColor.frag");
  if (fragmentShader == nullptr) {
    SDL_Log("Couldn't create fragment shader!");
    SDL_ReleaseGPUShader(myAppState->gpuDevice, vertexShader);
    return nullptr;
  }

  std::array vertexBufferDescriptions {
    SDL_GPUVertexBufferDescription {
      .slot = 0,
      .pitch = sizeof(Vertex),
      .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX,
      .instance_step_rate = 0
    }
  };

  std::array vertexAttributes {
    SDL_GPUVertexAttribute {
      .buffer_slot = 0,
      .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
      .location = 0,
      .offset = 0
		},
    SDL_GPUVertexAttribute {
      .buffer_slot = 0,
      .format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM,
      .location = 1,
      .offset = sizeof(float) * 3
    }
  };

  std::array colorTargetDescriptions {
    SDL_GPUColorTargetDescription {
      .format = SDL_GetGPUSwapchainTextureFormat(myAppState->gpuDevice, myAppState->window)
    }
  };

  SDL_GPUGraphicsPipelineCreateInfo pipelineCreateInfo = SDL_GPUGraphicsPipelineCreateInfo {
    .vertex_shader = vertexShader,
    .fragment_shader = fragmentShader,
    .vertex_input_state = SDL_GPUVertexInputState {
      .vertex_buffer_descriptions = vertexBufferDescriptions.data(),
      .num_vertex_buffers = vertexBufferDescriptions.size(),
      .vertex_attributes = vertexAttributes.data(),
      .num_vertex_attributes = vertexAttributes.size()
    },
    .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
    .rasterizer_state = SDL_GPURasterizerState {
      .fill_mode = SDL_GPU_FILLMODE_FILL,
      .cull_mode = SDL_GPU_CULLMODE_BACK,
      .front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE
    },
    .target_info = SDL_GPUGraphicsPipelineTargetInfo {
      .color_target_descriptions = colorTargetDescriptions.data(),
      .num_color_targets = colorTargetDescriptions.size()
    }
  };

  SDL_GPUGraphicsPipeline* pipeline = SDL_CreateGPUGraphicsPipeline(myAppState->gpuDevice, &pipelineCreateInfo);

  SDL_ReleaseGPUShader(myAppState->gpuDevice, vertexShader);
  SDL_ReleaseGPUShader(myAppState->gpuDevice, fragmentShader);

  return pipeline;
}

bool CreateVertexBuffer(MyAppState* myAppState, std::span<Vertex> vertices) {
  myAppState->numVertices = vertices.size();
  Uint32 verticesSize = myAppState->numVertices*sizeof(Vertex);

  SDL_GPUBufferCreateInfo vertexBufferCreateInfo = SDL_GPUBufferCreateInfo {
    .usage = SDL_GPU_BUFFERUSAGE_VERTEX,
    .size = verticesSize
  };
  myAppState->vertexBuffer = SDL_CreateGPUBuffer(myAppState->gpuDevice, &vertexBufferCreateInfo);
  if (myAppState->vertexBuffer == nullptr) {
    SDL_Log("Couldn't create vertex buffer: %s", SDL_GetError());
    return false;
  }

  SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo = SDL_GPUTransferBufferCreateInfo {
    .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
    .size = verticesSize
  };
  SDL_GPUTransferBuffer* transferBuffer = SDL_CreateGPUTransferBuffer(myAppState->gpuDevice, &transferBufferCreateInfo);
  if (transferBuffer == nullptr) {
    SDL_Log("Couldn't create transfer buffer: %s", SDL_GetError());
    return false;
  }

  Vertex* transferData = static_cast<Vertex*>(SDL_MapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer, false));
  if (transferData == nullptr) {
    SDL_Log("Couldn't map transfer buffer: %s", SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);
    return false;
  }
  SDL_memcpy(transferData, vertices.data(), verticesSize);
  SDL_UnmapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);

  SDL_GPUCommandBuffer* uploadCommandBuffer = SDL_AcquireGPUCommandBuffer(myAppState->gpuDevice);
  if (uploadCommandBuffer == nullptr) {
    SDL_Log("Couldn't acquire GPU command buffer: %s", SDL_GetError());
    return false;
  }

  SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(uploadCommandBuffer);
  SDL_GPUTransferBufferLocation bufferLocation = SDL_GPUTransferBufferLocation {
    .transfer_buffer = transferBuffer,
    .offset = 0
  };
  SDL_GPUBufferRegion bufferRegion = SDL_GPUBufferRegion {
    .buffer = myAppState->vertexBuffer,
    .offset = 0,
    .size = verticesSize
  };
  SDL_UploadToGPUBuffer(copyPass, &bufferLocation, &bufferRegion, false);
  SDL_EndGPUCopyPass(copyPass);

  if (!SDL_SubmitGPUCommandBuffer(uploadCommandBuffer)) {
    SDL_Log("Couldn't submit GPU command buffer: %s", SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);
    return false;
  }

  SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);

  return true;
}

// This function runs once at startup
SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[]) {
  MyAppState* myAppState = new MyAppState();
  *appstate = myAppState;

  myAppState->window = SDL_CreateWindow("Hello, SDL GPU!", 960, 544, 0);
  NULL_CHECK(myAppState->window, "Couldn't create window");

  SDL_GPUShaderFormat formatFlags = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL;
  myAppState->gpuDevice = SDL_CreateGPUDevice(formatFlags, /*debug mode*/ true, nullptr);
  NULL_CHECK(myAppState->gpuDevice, "Couldn't create GPU device");

  FALSE_CHECK(
    SDL_ClaimWindowForGPUDevice(myAppState->gpuDevice, myAppState->window),
    "Couldn't claim window for GPU device"
  );

  myAppState->pipeline = CreatePipeline(myAppState);
  NULL_CHECK(myAppState->pipeline, "Couldn't create graphics pipeline");

  std::array vertices {
    Vertex{-1.0f, -1.0f, 0.0f, 255, 0, 0, 255},
    Vertex{1.0f, -1.0f, 0.0f, 0, 255, 0, 255},
    Vertex{0.0f, 1.0f, 0.0f, 0, 0, 255, 255}
  };

  if (!CreateVertexBuffer(myAppState, vertices)) return SDL_APP_FAILURE;

	return SDL_APP_CONTINUE;
}

// This function runs when a new event (mouse input, keypresses, etc) occurs
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
  MyAppState* myAppState = static_cast<MyAppState*>(appstate);

	switch (event->type) {
	case SDL_EVENT_QUIT:
		// Quit the application with a success state
		return SDL_APP_SUCCESS;
  case SDL_EVENT_KEY_DOWN:
    switch (event->key.key) {
      case SDLK_ESCAPE:
        return SDL_APP_SUCCESS;
    }
	default:
		// Continue running the application
		return SDL_APP_CONTINUE;
	}
}

// This function runs once per frame, and is the heart of the application
SDL_AppResult SDL_AppIterate(void* appstate) {
  MyAppState* myAppState = static_cast<MyAppState*>(appstate);

  SDL_GPUCommandBuffer* commandBuffer = SDL_AcquireGPUCommandBuffer(myAppState->gpuDevice);
  NULL_CHECK(commandBuffer, "Couldn't acquire GPU command buffer");

  SDL_GPUTexture* swapchainTexture;
  FALSE_CHECK(
    SDL_WaitAndAcquireGPUSwapchainTexture(commandBuffer, myAppState->window, &swapchainTexture, nullptr, nullptr),
    "Couldn't acquire swapchain texture"
  );

  if (swapchainTexture != nullptr) {
    SDL_GPUColorTargetInfo colorTargetInfo = {
      .texture = swapchainTexture,
      .clear_color = SDL_FColor{0.4f, 0.6f, 0.9f, 1.0f},
      .load_op = SDL_GPU_LOADOP_CLEAR,
      .store_op = SDL_GPU_STOREOP_STORE
    };

    SDL_GPURenderPass* renderPass = SDL_BeginGPURenderPass(commandBuffer, &colorTargetInfo, 1, nullptr);

    SDL_BindGPUGraphicsPipeline(renderPass, myAppState->pipeline);
    std::array vertexBuffers {
      SDL_GPUBufferBinding {
        .buffer = myAppState->vertexBuffer,
        .offset = 0
      }
    };
    SDL_BindGPUVertexBuffers(renderPass, 0, vertexBuffers.data(), vertexBuffers.size());

    SDL_DrawGPUPrimitives(renderPass, myAppState->numVertices, 1, 0, 0);

    SDL_EndGPURenderPass(renderPass);
  }

  SDL_SubmitGPUCommandBuffer(commandBuffer);

	return SDL_APP_CONTINUE;
}

// This function runs once at shutdown
void SDL_AppQuit(void* appstate, SDL_AppResult result) {
  MyAppState* myAppState = static_cast<MyAppState*>(appstate);

  SDL_ReleaseGPUBuffer(myAppState->gpuDevice, myAppState->vertexBuffer);
  SDL_ReleaseGPUGraphicsPipeline(myAppState->gpuDevice, myAppState->pipeline);

  SDL_ReleaseWindowFromGPUDevice(myAppState->gpuDevice, myAppState->window);
  SDL_DestroyGPUDevice(myAppState->gpuDevice);
  SDL_DestroyWindow(myAppState->window);
  delete myAppState;
}
