#include <SDL3/SDL.h>
#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>

#include <glm/vec3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/matrix_clip_space.hpp>

#include <string>
#include <filesystem>
#include <vector>
#include <span>

#include "tiny_obj_c.h"
#include "tiny_gltf_v3.h"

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

struct XYZ {
  float x, y, z;
};

struct UV {
  float u, v;
};

struct Vertex {
  XYZ position;
  XYZ normal;
  UV uv;
};

struct Model {
  std::vector<Vertex> vertices;
  std::vector<Uint32> indices;
  std::vector<Uint8> texture;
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
  Uint32 numVertices = 0;
  SDL_GPUBuffer* indexBuffer = nullptr;
  Uint32 numIndices = 0;
  glm::vec2 rotation = {};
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

SDL_GPUGraphicsPipeline* CreatePipeline(MyAppState* myAppState, SDL_GPUFillMode fillMode) {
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
      .offset = offsetof(Vertex, position)
    },
    SDL_GPUVertexAttribute {
      .location = 1,
      .buffer_slot = 0,
      .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
      .offset = offsetof(Vertex, normal)
    },
    SDL_GPUVertexAttribute {
      .location = 2,
      .buffer_slot = 0,
      .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
      .offset = offsetof(Vertex, uv)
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
      .fill_mode = fillMode,
      .cull_mode = SDL_GPU_CULLMODE_NONE,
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

SDL_GPUTexture* LoadTexture(MyAppState* myAppState, SDL_IOStream* io) {
  SDL_Surface* raw = SDL_LoadSurface_IO(io, false);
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
  Uint32 textureSize = w * h * 4;
  SDL_GPUTransferBufferCreateInfo transferBufferCreateInfo = {
    .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
    .size = textureSize
  };
  SDL_GPUTransferBuffer* transferBuffer = SDL_CreateGPUTransferBuffer(myAppState->gpuDevice, &transferBufferCreateInfo);

  void* transferBufferMapped = SDL_MapGPUTransferBuffer(myAppState->gpuDevice, transferBuffer, false);
  SDL_memcpy(transferBufferMapped, rgba->pixels, textureSize);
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

int tg3_get_attr(tg3_primitive &primitive, const char* name) {
  for (int i = 0; i < primitive.attributes_count; i++) {
    tg3_str_int_pair attr = primitive.attributes[i];
    if (tg3_str_equals_cstr(attr.key, name)) return attr.value;
  }

  return -1;
}

Model* LoadOBJ(std::filesystem::path path, float scale) {
  tobj_scene_f scene;
  tobj_load_config cfg = tobj_default_config();
  tobj_diag diag = {0};

  size_t fileSize;
  const Uint8* bytes = static_cast<Uint8*>(SDL_LoadFile(path.c_str(), &fileSize));
  if (bytes == nullptr) return nullptr;

  if (tobj_load_obj_from_memory_f(&scene, bytes, fileSize, &cfg, &diag) != TOBJ_OK) {
    if (diag.err) fprintf(stderr, "%s\n", diag.err);
    return nullptr;
  }

  std::vector<Vertex> vertices;
  std::vector<Uint32> indices;

  for (size_t s = 0; s < scene.num_shapes; s++) {
    const tobj_mesh_f *mesh = &scene.shapes[s].mesh;
    for (size_t i = 0; i < mesh->num_indices; i++) {
      tobj_index idx = mesh->indices[i];
      
      XYZ position = ((XYZ*)scene.attrib.vertices.ptr)[idx.vertex_index];

      vertices.push_back({
        .position = {position.x * scale, position.y * scale, position.z * scale},
        .normal = ((XYZ*)scene.attrib.normals.ptr)[idx.normal_index],
        .uv = ((UV*)scene.attrib.texcoords.ptr)[idx.texcoord_index]
      });
      indices.push_back(i);
    }
  }

  return new Model {
    .vertices = vertices,
    .indices = indices
  };
}

Model* LoadGLB(std::filesystem::path path, float scale) {
  tinygltf3::Model modelContainer;
  tinygltf3::ErrorStack errors;

  size_t fileSize;
  const Uint8* bytes = static_cast<Uint8*>(SDL_LoadFile(path.c_str(), &fileSize));
  if (bytes == nullptr) {
    SDL_Log("Couldn't load GLB file from disk: %s", SDL_GetError());
    return nullptr;
  }

  tg3_error_code err = tinygltf3::parse(modelContainer, errors, bytes, fileSize);
  if (err != TG3_OK) {
    for (uint32_t i = 0; i < errors.count(); i++) {
      SDL_Log("[%d] %s\n", (int)errors.entry(i)->severity, errors.entry(i)->message ? errors.entry(i)->message : "(null)");
    }
    return nullptr;
  }

  // Process all meshes in the model
  std::vector<Vertex> vertices;
  std::vector<Uint32> indices;

  tg3_model* model = modelContainer.get();
  for (int iMesh = 0; iMesh < model->meshes_count; iMesh++) {
    tg3_mesh mesh = model->meshes[iMesh];
    for (int iPrimitive = 0; iPrimitive < mesh.primitives_count; iPrimitive++) {
      tg3_primitive primitive = mesh.primitives[iPrimitive];

      // Get indices
      const tg3_accessor    &indexAccessor   = model->accessors[primitive.indices];
      const tg3_buffer_view &indexBufferView = model->buffer_views[indexAccessor.buffer_view];
      const tg3_buffer      &indexBuffer     = model->buffers[indexBufferView.buffer];

      // Get vertex positions
      const tg3_accessor    &posAccessor   = model->accessors[tg3_get_attr(primitive, "POSITION")];
      const tg3_buffer_view &posBufferView = model->buffer_views[posAccessor.buffer_view];
      const tg3_buffer      &posBuffer     = model->buffers[posBufferView.buffer];

      // Get normals
      const tg3_accessor    &normalAccessor   = model->accessors[tg3_get_attr(primitive, "NORMAL")];
      const tg3_buffer_view &normalBufferView = model->buffer_views[normalAccessor.buffer_view];
      const tg3_buffer      &normalBuffer     = model->buffers[normalBufferView.buffer];

      // Get texture coordinates if available
      bool                  hasTexCoords       = tg3_get_attr(primitive, "TEXCOORD_0") != -1;
      const tg3_accessor    *texCoordAccessor   = nullptr;
      const tg3_buffer_view *texCoordBufferView = nullptr;
      const tg3_buffer      *texCoordBuffer     = nullptr;

      if (hasTexCoords) {
        texCoordAccessor   = &model->accessors[tg3_get_attr(primitive, "TEXCOORD_0")];
        texCoordBufferView = &model->buffer_views[texCoordAccessor->buffer_view];
        texCoordBuffer     = &model->buffers[texCoordBufferView->buffer];
      }

      uint32_t baseVertex = static_cast<uint32_t>(vertices.size());

      for (size_t i = 0; i < posAccessor.count; i++) {
        Vertex vertex = {};

        const float* pos = reinterpret_cast<const float*>(&posBuffer.data.data[posBufferView.byte_offset + posAccessor.byte_offset + i * 12]);
        vertex.position = {pos[0]*scale, pos[1]*scale, pos[2]*scale};

        if (hasTexCoords) {
          const float* texCoord = reinterpret_cast<const float*>(&texCoordBuffer->data.data[texCoordBufferView->byte_offset + texCoordAccessor->byte_offset + i * 8]);
          vertex.uv = {texCoord[0], texCoord[1]};
        }

        const float* norm = reinterpret_cast<const float*>(&normalBuffer.data.data[normalBufferView.byte_offset + normalAccessor.byte_offset + i * 12]);
        vertex.normal = {norm[0], norm[1], norm[2]};

        vertices.push_back(vertex);
      }

      const unsigned char *indexData   = &indexBuffer.data.data[indexBufferView.byte_offset + indexAccessor.byte_offset];
      size_t               indexCount  = indexAccessor.count;
      size_t               indexStride = 0;

      // Determine index stride based on component type
      if (indexAccessor.component_type == TG3_COMPONENT_TYPE_UNSIGNED_SHORT) {
        indexStride = sizeof(uint16_t);
      } else if (indexAccessor.component_type == TG3_COMPONENT_TYPE_UNSIGNED_INT) {
        indexStride = sizeof(uint32_t);
      } else if (indexAccessor.component_type == TG3_COMPONENT_TYPE_UNSIGNED_BYTE) {
        indexStride = sizeof(uint8_t);
      } else {
        throw std::runtime_error("Unsupported index component type");
      }

      indices.reserve(indices.size() + indexCount);

      for (size_t i = 0; i < indexCount; i++) {
      uint32_t index = 0;

      if (indexAccessor.component_type == TG3_COMPONENT_TYPE_UNSIGNED_SHORT)  {
        index = *reinterpret_cast<const uint16_t *>(indexData + i * indexStride);
      } else if (indexAccessor.component_type == TG3_COMPONENT_TYPE_UNSIGNED_INT) {
        index = *reinterpret_cast<const uint32_t *>(indexData + i * indexStride);
      } else if (indexAccessor.component_type == TG3_COMPONENT_TYPE_UNSIGNED_BYTE) {
        index = *reinterpret_cast<const uint8_t *>(indexData + i * indexStride);
      }

      indices.push_back(baseVertex + index);
      }
    }
  }

  const tg3_buffer_view* imageBufferView = &model->buffer_views[model->images[model->textures[model->materials[0].pbr_metallic_roughness.base_color_texture.index].source].buffer_view];
  tg3_buffer imageBuffer = model->buffers[imageBufferView->buffer];
  std::vector<Uint8> texture;
  for (int i = 0; i < imageBufferView->byte_length; i++) {
    texture.push_back(imageBuffer.data.data[imageBufferView->byte_offset + i]);
  }

  return new Model {
    .vertices = vertices,
    .indices = indices,
    .texture = texture
  };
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

  myAppState->pipeline = CreatePipeline(myAppState, SDL_GPU_FILLMODE_FILL);
  NULL_CHECK(myAppState->pipeline, "Couldn't create graphics pipeline");

  Model* model = LoadGLB(std::filesystem::path(SDL_GetBasePath()) / "Corset.glb", 100);
  // Model* model = LoadOBJ(std::filesystem::path(SDL_GetBasePath()) / "utah_teapot.obj", 1);

  myAppState->vertexBuffer = CreateBuffer(myAppState, std::span(model->vertices), SDL_GPU_BUFFERUSAGE_VERTEX);
  myAppState->numVertices = model->vertices.size();
  NULL_CHECK(myAppState->vertexBuffer, "Could not create vertex buffer");
  myAppState->indexBuffer = CreateBuffer(myAppState, std::span(model->indices), SDL_GPU_BUFFERUSAGE_INDEX);
  myAppState->numIndices = model->indices.size();
  NULL_CHECK(myAppState->vertexBuffer, "Could not create index buffer");

  SDL_IOStream* io;
  if (model->texture.size() > 0) {
    io = SDL_IOFromMem(model->texture.data(), model->texture.size());
  } else {
    io = SDL_IOFromFile("missing.png", "r");
  }
  myAppState->texture = LoadTexture(myAppState, io);
  NULL_CHECK(myAppState->texture, "Could not load texture");
  myAppState->sampler = CreateSampler(myAppState);
  NULL_CHECK(myAppState->sampler, "Could not create sampler");
  
  delete model;

  return SDL_APP_CONTINUE;
}

// This function runs when a new event (mouse input, keypresses, etc) occurs
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
  MyAppState* myAppState = static_cast<MyAppState*>(appstate);

  static bool dragging = false;

  switch (event->type) {
  case SDL_EVENT_QUIT:
    // Quit the application with a success state
    return SDL_APP_SUCCESS;
  case SDL_EVENT_KEY_DOWN:
    switch (event->key.key) {
      case SDLK_ESCAPE:
        return SDL_APP_SUCCESS;
      case SDLK_1:
        SDL_ReleaseGPUGraphicsPipeline(myAppState->gpuDevice, myAppState->pipeline);
        myAppState->pipeline = CreatePipeline(myAppState, SDL_GPU_FILLMODE_FILL);
        break;
      case SDLK_2:
        SDL_ReleaseGPUGraphicsPipeline(myAppState->gpuDevice, myAppState->pipeline);
        myAppState->pipeline = CreatePipeline(myAppState, SDL_GPU_FILLMODE_LINE);
        break;
    }
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (event->button.button == 1) dragging = event->button.down;
    break;
  case SDL_EVENT_MOUSE_MOTION:
    if (dragging) {
      myAppState->rotation.x += event->motion.xrel/50.0;
      myAppState->rotation.y += event->motion.yrel/50.0;
    }
    break;
  case SDL_EVENT_MOUSE_WHEEL:
    myAppState->rotation.x += event->wheel.x/5.0;
    myAppState->rotation.y -= event->wheel.y/5.0;
    break;
  default:
    // Continue running the application
    return SDL_APP_CONTINUE;
  }

  return SDL_APP_CONTINUE;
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
    glm::mat4 model = glm::rotate(glm::mat4(1.0f), myAppState->rotation.y, glm::vec3(1, 0, 0)) * glm::rotate(glm::mat4(1.0f), myAppState->rotation.x, glm::vec3(0, 1, 0));
    glm::mat4 view = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -10.0f));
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
