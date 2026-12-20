#include <SDL3/SDL.h>
#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>

#include <glm/vec3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/matrix_clip_space.hpp>

#include <string>
#include <filesystem>
#include <array>
#include <span>

#define TOBJ_ENABLE_FILE_IO
#include "tiny_obj_c.h"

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
  float x, y, z, u, v;
};

struct MyAppState {
  SDL_Window* window = nullptr;
  SDL_GPUDevice* gpuDevice = nullptr;
  SDL_GPUGraphicsPipeline* pipeline = nullptr;
  SDL_GPUTexture* texture = nullptr;
  SDL_GPUSampler* sampler = nullptr;
  SDL_GPUTexture* depthTexture = nullptr;
  Uint32 depthTextureWidth = 0;
  Uint32 depthTextureHeight = 0;
  SDL_GPUBuffer* vertexBuffer = nullptr;
  SDL_GPUBuffer* indexBuffer = nullptr;
  Uint32 numIndices = 0;
};

SDL_GPUShader* LoadShader(SDL_GPUDevice* device, const std::string& shaderFilename, Uint32 numUniforms, Uint32 numSamplers) {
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

  SDL_GPUShaderCreateInfo shaderInfo = {
    .code_size = fileSize,
    .code = static_cast<Uint8*>(code),
    .entrypoint = entrypoint,
    .format = format,
    .stage = stage,
    .num_samplers = numSamplers,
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
  SDL_GPUShader* vertexShader = LoadShader(myAppState->gpuDevice, "Vertex.vert", 1, 0);
  if (vertexShader == nullptr) {
    SDL_Log("Couldn't create vertex shader!");
    return nullptr;
  }

  SDL_GPUShader* fragmentShader = LoadShader(myAppState->gpuDevice, "Fragment.frag", 0, 1);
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
      .location = 0,
      .buffer_slot = 0,
      .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
      .offset = offsetof(Vertex, x)
    },
    SDL_GPUVertexAttribute {
      .location = 1,
      .buffer_slot = 0,
      .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
      .offset = offsetof(Vertex, u)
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
      .compare_op = SDL_GPU_COMPAREOP_LESS,
      .enable_depth_test = true,
      .enable_depth_write = true
    },
    .target_info = {
      .color_target_descriptions = colorTargetDescriptions.data(),
      .num_color_targets = colorTargetDescriptions.size(),
      .depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D16_UNORM,
      .has_depth_stencil_target = true
    }
  };

  SDL_GPUGraphicsPipeline* pipeline = SDL_CreateGPUGraphicsPipeline(myAppState->gpuDevice, &pipelineCreateInfo);

  SDL_ReleaseGPUShader(myAppState->gpuDevice, vertexShader);
  SDL_ReleaseGPUShader(myAppState->gpuDevice, fragmentShader);

  return pipeline;
}

template <typename T> SDL_GPUBuffer* CreateBuffer(MyAppState* myAppState, std::span<T> items, SDL_GPUBufferUsageFlags usage) {
  SDL_GPUBufferCreateInfo bufferCreateInfo = {
    .usage = usage,
    .size = static_cast<Uint32>(items.size_bytes())
  };
  SDL_GPUBuffer* buffer = SDL_CreateGPUBuffer(myAppState->gpuDevice, &bufferCreateInfo);
  if (buffer == nullptr) {
    SDL_Log("Couldn't create buffer: %s", SDL_GetError());
    return nullptr;
  }

  SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo = {
    .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
    .size = static_cast<Uint32>(items.size_bytes())
  };
  SDL_GPUTransferBuffer* transferBuffer = SDL_CreateGPUTransferBuffer(myAppState->gpuDevice, &transferBufferCreateInfo);
  if (transferBuffer == nullptr) {
    SDL_Log("Couldn't create transfer buffer: %s", SDL_GetError());
    return nullptr;
  }

  void* transferData = SDL_MapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer, false);
  if (transferData == nullptr) {
    SDL_Log("Couldn't map transfer buffer: %s", SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);
    return nullptr;
  }
  SDL_memcpy(transferData, items.data(), items.size_bytes());
  SDL_UnmapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);

  SDL_GPUCommandBuffer* uploadCommandBuffer = SDL_AcquireGPUCommandBuffer(myAppState->gpuDevice);
  if (uploadCommandBuffer == nullptr) {
    SDL_Log("Couldn't acquire GPU command buffer: %s", SDL_GetError());
    return nullptr;
  }

  SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(uploadCommandBuffer);
  SDL_GPUTransferBufferLocation bufferLocation = {
    .transfer_buffer = transferBuffer,
    .offset = 0
  };
  SDL_GPUBufferRegion bufferRegion = {
    .buffer = buffer,
    .offset = 0,
    .size = static_cast<Uint32>(items.size_bytes())
  };
  SDL_UploadToGPUBuffer(copyPass, &bufferLocation, &bufferRegion, false);
  SDL_EndGPUCopyPass(copyPass);

  if (!SDL_SubmitGPUCommandBuffer(uploadCommandBuffer)) {
    SDL_Log("Couldn't submit GPU command buffer: %s", SDL_GetError());
    SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);
    return nullptr;
  }

  SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);

  return buffer;
}

SDL_GPUTexture* LoadTexture(MyAppState* myAppState, std::string path) {
  path = SDL_GetBasePath() + path;
  SDL_Surface* raw = SDL_LoadPNG(path.c_str());
  if (raw == nullptr) return nullptr;
  SDL_Surface* rgba = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
  SDL_DestroySurface(raw);

  Uint32 w = rgba->w;
  Uint32 h = rgba->h;

  SDL_GPUTextureCreateInfo textureCreateInfo = {
    .type = SDL_GPU_TEXTURETYPE_2D,
    .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
    .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
    .width = w,
    .height = h,
    .layer_count_or_depth = 1,
    .num_levels = static_cast<Uint32>(SDL_MostSignificantBitIndex32(SDL_max(w, h)) + 1)
  };
  SDL_GPUTexture* texture = SDL_CreateGPUTexture(myAppState->gpuDevice, &textureCreateInfo);
  Uint32 bytes = w * h * 4;
  SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo = {
    .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
    .size = bytes
  };
  SDL_GPUTransferBuffer* transferBuffer = SDL_CreateGPUTransferBuffer(myAppState->gpuDevice, &transferBufferCreateInfo);

  void* transferBufferMapped = SDL_MapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer, false);
  SDL_memcpy(transferBufferMapped, rgba->pixels, bytes);
  SDL_UnmapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);
  SDL_DestroySurface(rgba);

  SDL_GPUCommandBuffer* commandBuffer = SDL_AcquireGPUCommandBuffer(myAppState->gpuDevice);
  SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(commandBuffer);

  SDL_GPUTextureTransferInfo textureTransferInfo = {
    .transfer_buffer = transferBuffer,
    .offset = 0,
    .pixels_per_row = w,
    .rows_per_layer = h
  };

  SDL_GPUTextureRegion textureRegion = {
    .texture = texture,
    .mip_level = 0,
    .w = w,
    .h = h,
    .d = 1
  };

  SDL_UploadToGPUTexture(copyPass, &textureTransferInfo, &textureRegion, false);
  SDL_EndGPUCopyPass(copyPass);

  SDL_GenerateMipmapsForGPUTexture(commandBuffer, texture);

  SDL_SubmitGPUCommandBuffer(commandBuffer);
  SDL_ReleaseGPUTransferBuffer(myAppState->gpuDevice, transferBuffer);

  return texture;
}

SDL_GPUSampler* CreateSampler(MyAppState* myAppState) {
  SDL_GPUSamplerCreateInfo samplerCreateInfo = {
    .min_filter = SDL_GPU_FILTER_NEAREST,
    .mag_filter = SDL_GPU_FILTER_NEAREST,
    .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
    .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT,
    .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT,
    .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT,
    .min_lod = 0.0f,
    .max_lod = 1000.0f
  };

  return SDL_CreateGPUSampler(myAppState->gpuDevice, &samplerCreateInfo);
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

  myAppState->window = SDL_CreateWindow("Hello, SDL GPU!", 960, 544, SDL_WINDOW_RESIZABLE);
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

  // std::array vertices = {
  //   Vertex {-0.5f, -0.5f,  0.5f,  0.0f, 1.0f},
  //   Vertex { 0.5f, -0.5f,  0.5f,  1.0f, 1.0f},
  //   Vertex { 0.5f,  0.5f,  0.5f,  1.0f, 0.0f},
  //   Vertex {-0.5f,  0.5f,  0.5f,  0.0f, 0.0f},
  //   // back (z = -0.5)
  //   Vertex { 0.5f, -0.5f, -0.5f,  0.0f, 1.0f},
  //   Vertex {-0.5f, -0.5f, -0.5f,  1.0f, 1.0f},
  //   Vertex {-0.5f,  0.5f, -0.5f,  1.0f, 0.0f},
  //   Vertex { 0.5f,  0.5f, -0.5f,  0.0f, 0.0f},
  //   // right (x = +0.5)
  //   Vertex { 0.5f, -0.5f,  0.5f,  0.0f, 1.0f},
  //   Vertex { 0.5f, -0.5f, -0.5f,  1.0f, 1.0f},
  //   Vertex { 0.5f,  0.5f, -0.5f,  1.0f, 0.0f},
  //   Vertex { 0.5f,  0.5f,  0.5f,  0.0f, 0.0f},
  //   // left (x = -0.5)
  //   Vertex {-0.5f, -0.5f, -0.5f,  0.0f, 1.0f},
  //   Vertex {-0.5f, -0.5f,  0.5f,  1.0f, 1.0f},
  //   Vertex {-0.5f,  0.5f,  0.5f,  1.0f, 0.0f},
  //   Vertex {-0.5f,  0.5f, -0.5f,  0.0f, 0.0f},
  //   // top (y = +0.5)
  //   Vertex {-0.5f,  0.5f,  0.5f,  0.0f, 1.0f},
  //   Vertex { 0.5f,  0.5f,  0.5f,  1.0f, 1.0f},
  //   Vertex { 0.5f,  0.5f, -0.5f,  1.0f, 0.0f},
  //   Vertex {-0.5f,  0.5f, -0.5f,  0.0f, 0.0f},
  //   // bottom (y = -0.5)
  //   Vertex {-0.5f, -0.5f, -0.5f,  0.0f, 1.0f},
  //   Vertex { 0.5f, -0.5f, -0.5f,  1.0f, 1.0f},
  //   Vertex { 0.5f, -0.5f,  0.5f,  1.0f, 0.0f},
  //   Vertex {-0.5f, -0.5f,  0.5f,  0.0f, 0.0f},
  // };

  // std::array<Uint32, 36> indices = {};
  // for (int f = 0; f < 6; f++) {
  //   indices[f*6 + 0] = f*4 + 0;
  //   indices[f*6 + 1] = f*4 + 1;
  //   indices[f*6 + 2] = f*4 + 2;
  //   indices[f*6 + 3] = f*4 + 2;
  //   indices[f*6 + 4] = f*4 + 3;
  //   indices[f*6 + 5] = f*4 + 0;
  // }

  tobj_scene_f scene;
  tobj_load_config cfg = tobj_default_config();   // triangulate = true
  tobj_diag diag = {0};

  std::filesystem::path path = std::filesystem::path(SDL_GetBasePath()) / "utah_teapot.obj";
  size_t fileSize;
  const Uint8* bytes = static_cast<Uint8*>(SDL_LoadFile(path.c_str(), &fileSize));
  NULL_CHECK(bytes, "Couldn't load OBJ file from disk");

  if (tobj_load_obj_from_memory_f(&scene, bytes, fileSize, &cfg, &diag) != TOBJ_OK) {
    if (diag.err) fprintf(stderr, "%s\n", diag.err);
    return SDL_APP_FAILURE;
  }

  std::vector<Vertex> vertices;
  std::vector<Uint32> indices;

  for (size_t s = 0; s < scene.num_shapes; s++) {
    const tobj_mesh_f *mesh = &scene.shapes[s].mesh;
    for (size_t i = 0; i < mesh->num_indices; i++) {
      tobj_index idx = mesh->indices[i];
      float x = scene.attrib.vertices.ptr[3 * idx.vertex_index + 0];
      float y = scene.attrib.vertices.ptr[3 * idx.vertex_index + 1];
      float z = scene.attrib.vertices.ptr[3 * idx.vertex_index + 2];

      float u = scene.attrib.texcoords.ptr[2 * idx.texcoord_index + 0];
      float v = scene.attrib.texcoords.ptr[2 * idx.texcoord_index + 1];

      vertices.push_back({x, y, z, u, v});
      indices.push_back(idx.vertex_index);
    }
  }

  tobj_scene_free_f(&scene);
  tobj_diag_free(&diag, NULL);

  myAppState->vertexBuffer = CreateBuffer(myAppState, std::span(vertices), SDL_GPU_BUFFERUSAGE_VERTEX);
  NULL_CHECK(myAppState->vertexBuffer, "Could not create vertex buffer");
  myAppState->indexBuffer = CreateBuffer(myAppState, std::span(indices), SDL_GPU_BUFFERUSAGE_INDEX);
  myAppState->numIndices = indices.size();
  NULL_CHECK(myAppState->vertexBuffer, "Could not create index buffer");

  myAppState->texture = LoadTexture(myAppState, "cube.png");
  NULL_CHECK(myAppState->texture, "Could not load texture");
  myAppState->sampler = CreateSampler(myAppState);
  NULL_CHECK(myAppState->sampler, "Could not create sampler");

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
      .clear_color = SDL_FColor {0.4f, 0.6f, 0.9f, 1.0f},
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
    SDL_BindGPUIndexBuffer(renderPass, &indexBuffer, SDL_GPU_INDEXELEMENTSIZE_32BIT);

    SDL_GPUTextureSamplerBinding textureSamplerBinding = {
      .texture = myAppState->texture,
      .sampler = myAppState->sampler
    };
    SDL_BindGPUFragmentSamplers(renderPass, 0, &textureSamplerBinding, 1);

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

  SDL_ReleaseGPUTexture(myAppState->gpuDevice, myAppState->texture);
  SDL_ReleaseGPUSampler(myAppState->gpuDevice, myAppState->sampler);
  SDL_ReleaseGPUTexture(myAppState->gpuDevice, myAppState->depthTexture);
  SDL_ReleaseGPUBuffer(myAppState->gpuDevice, myAppState->vertexBuffer);
  SDL_ReleaseGPUBuffer(myAppState->gpuDevice, myAppState->indexBuffer);
  SDL_ReleaseGPUGraphicsPipeline(myAppState->gpuDevice, myAppState->pipeline);

  SDL_ReleaseWindowFromGPUDevice(myAppState->gpuDevice, myAppState->window);
  SDL_DestroyGPUDevice(myAppState->gpuDevice);
  SDL_DestroyWindow(myAppState->window);
  delete myAppState;
}
