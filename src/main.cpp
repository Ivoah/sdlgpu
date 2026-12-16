#include <SDL3/SDL.h>
#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>
#include <string>
#include <filesystem>
#include <array>
#include <span>
#include <random>

#include <glm/vec3.hpp> // glm::vec3
#include <glm/vec4.hpp> // glm::vec4
#include <glm/mat4x4.hpp> // glm::mat4
#include <glm/ext/matrix_transform.hpp> // glm::translate, glm::rotate, glm::scale
#include <glm/ext/matrix_clip_space.hpp> // glm::perspective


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
  SDL_GPUTexture* depthTexture = nullptr;
  Uint32 depthTextureWidth = 0;
  Uint32 depthTextureHeight = 0;
  SDL_GPUBuffer* vertexBuffer = nullptr;
  SDL_GPUBuffer* indexBuffer = nullptr;
  Uint32 numVertices = 0;
  Uint32 numIndices = 0;
};

SDL_GPUShader* LoadShader(SDL_GPUDevice* device, const std::string& shaderFilename, Uint32 numUniforms) {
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
    .stage = stage,
    .num_uniform_buffers = numUniforms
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
  SDL_GPUShader* vertexShader = LoadShader(myAppState->gpuDevice, "OnlyPosition.vert", 1);
  if (vertexShader == nullptr) {
    SDL_Log("Couldn't create vertex shader!");
    return nullptr;
  }

  SDL_GPUShader* fragmentShader = LoadShader(myAppState->gpuDevice, "SolidColor.frag", 0);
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

  SDL_GPUGraphicsPipelineCreateInfo pipelineCreateInfo = {
    .vertex_shader = vertexShader,
    .fragment_shader = fragmentShader,
    .vertex_input_state = {
      .vertex_buffer_descriptions = vertexBufferDescriptions.data(),
      .num_vertex_buffers = vertexBufferDescriptions.size(),
      .vertex_attributes = vertexAttributes.data(),
      .num_vertex_attributes = vertexAttributes.size()
    },
    .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
    .rasterizer_state = {
      .fill_mode = SDL_GPU_FILLMODE_FILL,
      .cull_mode = SDL_GPU_CULLMODE_BACK,
      .front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE
    },
    .depth_stencil_state = {
      .enable_depth_test = true,
      .enable_depth_write = true,
      .compare_op = SDL_GPU_COMPAREOP_LESS
    },
    .target_info = {
      .color_target_descriptions = colorTargetDescriptions.data(),
      .num_color_targets = colorTargetDescriptions.size(),
      .has_depth_stencil_target = true,
      .depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D16_UNORM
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

bool CreateIndexBuffer(MyAppState* myAppState, std::span<Uint16> indices) {
  myAppState->numIndices = indices.size();
  Uint32 indicesSize = myAppState->numIndices*sizeof(Uint16);

  SDL_GPUBufferCreateInfo indexBufferCreateInfo = SDL_GPUBufferCreateInfo {
    .usage = SDL_GPU_BUFFERUSAGE_INDEX,
    .size = indicesSize
  };
  myAppState->indexBuffer = SDL_CreateGPUBuffer(myAppState->gpuDevice, &indexBufferCreateInfo);
  if (myAppState->indexBuffer == nullptr) {
    SDL_Log("Couldn't create index buffer: %s", SDL_GetError());
    return false;
  }

  SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo = SDL_GPUTransferBufferCreateInfo {
    .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
    .size = indicesSize
  };
  SDL_GPUTransferBuffer* transferBuffer = SDL_CreateGPUTransferBuffer(myAppState->gpuDevice, &transferBufferCreateInfo);
  if (transferBuffer == nullptr) {
    SDL_Log("Couldn't create transfer buffer: %s", SDL_GetError());
    return false;
  }

  Uint16* transferData = static_cast<Uint16*>(SDL_MapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer, false));
  if (transferData == nullptr) {
    SDL_Log("Couldn't map transfer buffer: %s", SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);
    return false;
  }
  SDL_memcpy(transferData, indices.data(), indicesSize);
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
    .buffer = myAppState->indexBuffer,
    .offset = 0,
    .size = indicesSize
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

bool ResizeDepthTexture(MyAppState* myAppState, Uint32 width, Uint32 height) {
  if (myAppState->depthTexture && myAppState->depthTextureWidth == width && myAppState->depthTextureHeight == height) return true;
  if (myAppState->depthTexture) SDL_ReleaseGPUTexture(myAppState->gpuDevice, myAppState->depthTexture);

  SDL_GPUTextureCreateInfo textureCreateInfo = {
    .type                 = SDL_GPU_TEXTURETYPE_2D,
    .format               = SDL_GPU_TEXTUREFORMAT_D16_UNORM,
    .usage                = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,
    .width                = width,
    .height               = height,
    .layer_count_or_depth = 1,
    .num_levels           = 1,
    .sample_count         = SDL_GPU_SAMPLECOUNT_1
  };

  myAppState->depthTexture = SDL_CreateGPUTexture(myAppState->gpuDevice, &textureCreateInfo);
  if (!myAppState->depthTexture) return false;
  myAppState->depthTextureWidth = width;
  myAppState->depthTextureHeight = height;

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

  std::random_device rd;  // a seed source for the random number engine
  std::mt19937 gen(rd()); // mersenne_twister_engine seeded with rd()
  std::uniform_int_distribution<> distrib(0, 255);

  std::array vertices {
    // front face (z = +0.5)
    Vertex {-0.5f, -0.5f,  0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 0
    Vertex { 0.5f, -0.5f,  0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 1
    Vertex { 0.5f,  0.5f,  0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 2
    Vertex {-0.5f,  0.5f,  0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 3
    // back face (z = -0.5)
    Vertex {-0.5f, -0.5f, -0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 4
    Vertex { 0.5f, -0.5f, -0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 5
    Vertex { 0.5f,  0.5f, -0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 6
    Vertex {-0.5f,  0.5f, -0.5f,  static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), static_cast<Uint8>(distrib(gen)), 255},  // 7
  };

  std::array<Uint16, 36> indices {
    0, 1, 2,  2, 3, 0,   // front
    5, 4, 7,  7, 6, 5,   // back
    1, 5, 6,  6, 2, 1,   // right
    4, 0, 3,  3, 7, 4,   // left
    3, 2, 6,  6, 7, 3,   // top
    4, 5, 1,  1, 0, 4,   // bottom
  };

  if (!CreateVertexBuffer(myAppState, vertices)) return SDL_APP_FAILURE;
  if (!CreateIndexBuffer(myAppState, indices)) return SDL_APP_FAILURE;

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
  Uint32 width, height;
  FALSE_CHECK(
    SDL_WaitAndAcquireGPUSwapchainTexture(commandBuffer, myAppState->window, &swapchainTexture, &width, &height),
    "Couldn't acquire swapchain texture"
  );

  if (swapchainTexture != nullptr) {
    FALSE_CHECK(ResizeDepthTexture(myAppState, width, height), "Could not create depth texture");

    SDL_GPUColorTargetInfo colorTargetInfo = {
      .texture = swapchainTexture,
      .clear_color = SDL_FColor{0.4f, 0.6f, 0.9f, 1.0f},
      .load_op = SDL_GPU_LOADOP_CLEAR,
      .store_op = SDL_GPU_STOREOP_STORE
    };

    SDL_GPUDepthStencilTargetInfo depthTargetInfo = {
      .texture          = myAppState->depthTexture,
      .clear_depth      = 1.0f,
      .load_op          = SDL_GPU_LOADOP_CLEAR,
      .store_op         = SDL_GPU_STOREOP_DONT_CARE,
      .stencil_load_op  = SDL_GPU_LOADOP_CLEAR,
      .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE
    };

    SDL_GPURenderPass* renderPass = SDL_BeginGPURenderPass(commandBuffer, &colorTargetInfo, 1, &depthTargetInfo);

    SDL_BindGPUGraphicsPipeline(renderPass, myAppState->pipeline);
    std::array vertexBuffers {
      SDL_GPUBufferBinding {
        .buffer = myAppState->vertexBuffer,
        .offset = 0
      }
    };
    SDL_BindGPUVertexBuffers(renderPass, 0, vertexBuffers.data(), vertexBuffers.size());

    SDL_GPUBufferBinding indexBuffer = {
      .buffer = myAppState->indexBuffer,
      .offset = 0
    };
    SDL_BindGPUIndexBuffer(renderPass, &indexBuffer, SDL_GPU_INDEXELEMENTSIZE_16BIT);

    float t = SDL_GetTicks() / 1000.0f;
    glm::mat4 model = glm::rotate(glm::mat4(1.0f), t*0.9f, glm::vec3(0, 1, 0)) * glm::rotate(glm::mat4(1.0f), t*0.6f, glm::vec3(1, 0, 0));
    glm::mat4 view = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -3.0f));
    glm::mat4 projection = glm::perspective(SDL_PI_F / 3.0f, float(width)/float(height), 0.1f, 100.0f);
    glm::mat4 mvp = projection*view*model;

    SDL_PushGPUVertexUniformData(commandBuffer, 0, &mvp, sizeof(mvp));

    SDL_DrawGPUIndexedPrimitives(renderPass, myAppState->numIndices, 1, 0, 0, 0);
    
    SDL_EndGPURenderPass(renderPass);
  }

  SDL_SubmitGPUCommandBuffer(commandBuffer);

	return SDL_APP_CONTINUE;
}

// This function runs once at shutdown
void SDL_AppQuit(void* appstate, SDL_AppResult result) {
  MyAppState* myAppState = static_cast<MyAppState*>(appstate);

  SDL_ReleaseGPUTexture(myAppState->gpuDevice, myAppState->depthTexture);
  SDL_ReleaseGPUBuffer(myAppState->gpuDevice, myAppState->vertexBuffer);
  SDL_ReleaseGPUBuffer(myAppState->gpuDevice, myAppState->indexBuffer);
  SDL_ReleaseGPUGraphicsPipeline(myAppState->gpuDevice, myAppState->pipeline);

  SDL_ReleaseWindowFromGPUDevice(myAppState->gpuDevice, myAppState->window);
  SDL_DestroyGPUDevice(myAppState->gpuDevice);
  SDL_DestroyWindow(myAppState->window);
  delete myAppState;
}
