#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
// coz RAII functions treat eErrorOutOfDateKHR as an error and may
// throw an exception instead of returning the result
#define VULKAN_HPP_HANDLE_ERROR_OUT_OF_DATE_AS_SUCCESS
#define STB_IMAGE_IMPLEMENTATION

#define TINYOBJLOADER_IMPLEMENTATION
#include <tiny_obj_loader.h>

#define GLM_ENABLE_EXPERIMENTAL

// TO use C++ 20 designated initializers for vulkan structures, must be defined
// before including the vulkan-hpp headers
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <fstream>
#include <functional>
#include <ios>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <sys/types.h>
#include <tuple>
#include <unordered_map>
#include <utility>

#include <cstdint>
#include <cstring>
#include <vector>
#include <vulkan/vk_platform.h>
#include <vulkan/vulkan.hpp>
#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_enums.hpp>
#include <vulkan/vulkan_structs.hpp>

#include "GLFW/glfw3.h"
#include "stb/stb_image.h"
#include "vulkan/vulkan_raii.hpp"
#include <cstdlib>
#include <exception>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/vector_float2.hpp>
#include <glm/ext/vector_float3.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/hash.hpp>
#include <glm/trigonometric.hpp>
#include <iostream>
#include <stdexcept>

// static constexpr const char* SHADER_SPV_PATH = "build/slang.spv";

constexpr int MAX_FRAMES_IN_FLIGHT = 2;

// RAII wrapper
// GLFW -- window management
class GLFWGuard {
public:
  // acquire resource
  GLFWGuard() {
    if (!glfwInit()) {
      throw std::runtime_error("failed to initialize GLFW");
    }
  }

  // release resource
  ~GLFWGuard() { glfwTerminate(); }

  // disable copy operations to prevent ambiguity when attempting to free
  // resource for 2 objects owning the same GLFW init lifetime
  GLFWGuard(const GLFWGuard &) = delete;
  GLFWGuard &operator=(const GLFWGuard &) = delete;
};

/*
 * VALIDATION LAYER -intercepts vulkan ops for incorrect API usage
 * we want VK_LAYER_KHRONOS_validation
 */

// debug callback -> vulkan calls it when a qualifying diagnostic message is
// generated
static VKAPI_ATTR VkBool32 VKAPI_CALL
debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
              VkDebugUtilsMessageTypeFlagsEXT messageType,
              const VkDebugUtilsMessengerCallbackDataEXT *pCallbackData,
              void *pUserData) {
  std::cerr << "VALIDATION: " << pCallbackData->pMessage << "\n";

  return VK_FALSE;
}

// debug messenger config
vk::DebugUtilsMessengerCreateInfoEXT makeDebugMessengerCreateInfo() {
  vk::DebugUtilsMessengerCreateInfoEXT createInfo{};

  /*
   * - eWarning: Potential problems.
   * - eError: More serious problems.
   */
  createInfo.messageSeverity =
      vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
      vk::DebugUtilsMessageSeverityFlagBitsEXT::eError;

  createInfo.messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                           vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance |
                           vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation;

  // 'pfnUserCallback" tells vulkan which function it should call when a
  // qualifying debug message is generated
  createInfo.pfnUserCallback =
      debugCallback; // debugCallback decays into a function pointer when called
                     // like this
                     //
  return createInfo;
}

struct Vertex {
  glm::vec3 pos;
  glm::vec3 color;
  glm::vec2 texCoord;

  static vk::VertexInputBindingDescription getBindingDescription() {
    return {.binding = 0,
            .stride = sizeof(Vertex),
            .inputRate = vk::VertexInputRate::eVertex};
  }

  static std::array<vk::VertexInputAttributeDescription, 3>
  getAttributeDescriptions() {
    /// shader input {inPosition, inColor}=(0,1)
    return {{{.location = 0,
              .binding = 0,
              .format = vk::Format::eR32G32B32Sfloat,
              .offset = offsetof(Vertex, pos)},

             {.location = 1,
              .binding = 0,
              .format = vk::Format::eR32G32B32Sfloat,
              .offset = offsetof(Vertex, color)},

             {.location = 2,
              .binding = 0,
              .format = vk::Format::eR32G32Sfloat,
              .offset = offsetof(Vertex, texCoord)}}};
  }

  bool operator==(const Vertex &other) const {
    return pos == other.pos && color == other.color &&
           texCoord == other.texCoord;
  }
};

namespace std {
template <> struct hash<Vertex> {
  size_t operator()(Vertex const &vertex) const {
    size_t posHash = hash<glm::vec3>()(vertex.pos);
    size_t colorHash = hash<glm::vec3>()(vertex.color);
    size_t texHash = hash<glm::vec2>()(vertex.texCoord);

    size_t combined = (posHash ^ (colorHash << 1));
    combined = combined >> 1;
    combined = combined ^ (texHash << 1);
    return combined;
  }
};
} // namespace std

class HelloTriangleApplication {
public:
  void run() {
    initWindow();
    initVulkan();
    mainLoop();
  }

  ~HelloTriangleApplication() { cleanup(); }

private:
  static constexpr int width = 800;
  static constexpr int height = 600;
  const std::string MODEL_PATH = "models/viking_room.obj";
  const std::string TEXTURE_PATH = "textures/viking_room.png";

  /*
   * order maintained, objects destroyed in reverse declaration order
   */
  GLFWGuard glfwGuard;
  GLFWwindow *window = nullptr;

  // the debug messenger must be destroyed before its instance, and the instance
  // must be destroyed before the context
  vk::raii::Context context; // entry point for vulkan raii system
  vk::raii::Instance instance =
      nullptr; // declares a raii wrapper for a vulkan instance
  vk::raii::DebugUtilsMessengerEXT debugMessenger = nullptr;

  // presentation target
  vk::raii::SurfaceKHR surface = nullptr;

  // physical and logical devices
  vk::raii::PhysicalDevice physicalDevice =
      nullptr; // selected actual GPU e.g discrete, integrated
  vk::raii::Device device =
      nullptr; // logical device to interface with our selected physical device

  // shader resources
  vk::raii::ShaderModule shaderModule = nullptr;
  // shader stage creation for the 2 entry points vertMain and fragMain
  // using array coz it's known at compile time and it's fixed size
  std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};

  // queues
  vk::raii::Queue graphicsQueue =
      nullptr; // a queue is where we submit gpu work( capabilities classes:
  // graphics(rendering ops), compute(general purpose GPU
  // computation), transfer(memory transfer ops))
  vk::raii::Queue presentationQueue = nullptr;

  struct QueueFamilyIndices {
    std::optional<uint32_t> graphicsFamily;
    std::optional<uint32_t> presentFamily;

    bool is_complete() const {
      return graphicsFamily.has_value() && presentFamily.has_value();
    }
  };
  QueueFamilyIndices queueFamilyIndices;

  // swapchain
  vk::raii::SwapchainKHR swapChain = nullptr; // owns the vulkan swapchain
  std::vector<vk::Image>
      swapChainImages; // contains handles to images owned by swapchain
  std::vector<vk::raii::ImageView> swapChainImageViews; // owns the created
                                                        // image views
  vk::SurfaceFormatKHR
      swapChainSurfaceFormat{};   // store selected format and color space
  vk::Extent2D swapChainExtent{}; // sotores image dimensions

  // index of queue family we wanna use for graphics operation
  // uint32_t graphicsQueueFamilyIndex = 0;

  vk::raii::DescriptorSetLayout descriptorSetLayout = nullptr;

  // graphics pipeline layout
  vk::raii::PipelineLayout pipelineLayout = nullptr;
  vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
  vk::VertexInputBindingDescription vertexBindingDescription{};
  std::array<vk::VertexInputAttributeDescription, 3>
      vertexAttributeDescriptions{};
  vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
  vk::PipelineViewportStateCreateInfo viewportState{};
  vk::PipelineRasterizationStateCreateInfo rasterizer{};
  vk::PipelineMultisampleStateCreateInfo multisampling{};
  vk::PipelineColorBlendAttachmentState
      colorBlendAttachment{}; // blending for an individual color attachment
  vk::PipelineColorBlendStateCreateInfo
      colorBlending{}; // overall blending config
  std::array<vk::DynamicState, 2> dynamicStates{};
  vk::PipelineDynamicStateCreateInfo dynamicState{};

  // graphics pipeline
  vk::raii::Pipeline graphicsPipeline = nullptr;

  // command pool -> alloc command buffers for the graphics queue family
  vk::raii::CommandPool commandPool = nullptr;

  // command buffer -> records the commands for one frame
  std::vector<vk::raii::CommandBuffer> commandBuffers;

  // semaphores (GPU to GPU synchronization)
  // signalled by swapchain image acquisition
  std::vector<vk::raii::Semaphore> presentCompleteSemaphores;
  // one render-finished semaphore per swapchain image
  std::vector<vk::raii::Semaphore> renderFinishedSemaphores;

  // CPU to GPU synchronization
  // signals completion of the graphics submission
  std::vector<vk::raii::Fence> inFlightFences;

  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;

  /// device buffer
  vk::raii::Buffer vertexBuffer = nullptr;
  vk::raii::DeviceMemory vertexBufferMemory = nullptr;

  vk::raii::Buffer indexBuffer = nullptr; // position and color records
  vk::raii::DeviceMemory indexBufferMemory = nullptr; // image vertex references

  vk::raii::DescriptorPool descriptorPool = nullptr;
  std::vector<vk::raii::DescriptorSet> descriptorSets;
  // as much uniform buffers as MAX_FRAME_IN_FLIGHT
  std::vector<vk::raii::Buffer> uniformBuffers;
  std::vector<vk::raii::DeviceMemory>
      uniformBuffersMemory;                 // mem bound to the uniform buffer
  std::vector<void *> uniformBuffersMapped; // cpu ptr to write into that memory

  // stores image data for the fragment shader sampling
  uint32_t mipLevels = 0;
  vk::raii::Image textureImage = nullptr;
  vk::raii::DeviceMemory textureImageMemory = nullptr;
  vk::raii::ImageView textureImageView = nullptr;
  vk::raii::Sampler textureSampler = nullptr;

  vk::SampleCountFlagBits msaaSamples = vk::SampleCountFlagBits::e1;

  // stores depth values used by the depth-testing stage
  std::vector<vk::raii::Image> depthImages;
  std::vector<vk::raii::DeviceMemory> depthImageMemories;
  std::vector<vk::raii::ImageView> depthImageViews;

  vk::raii::Image colorImage = nullptr;
  vk::raii::DeviceMemory colorImageMemory = nullptr;
  vk::raii::ImageView colorImageView = nullptr;

  vk::Format depthFormat{};

  uint32_t frameIndex = 0;
  bool framebufferResized = false;

  // CPU to GPU synchronization
  // signals completion of the graphics submission
  // vk::raii::Fence drawFence = nullptr;

  struct SwapChainSupportDetails {
    vk::SurfaceCapabilitiesKHR capabilities; // what image dimensions, counts
                                             // and usage options are supported?
    std::vector<vk::SurfaceFormatKHR>
        formats; // what pixel format and color spaces are supported
    std::vector<vk::PresentModeKHR>
        presentModes; // how can completed images be scheduled for display e.g.
                      // fifo, immediate ...
  };

  struct UniformBufferObject {
    alignas(16) glm::mat4 model;
    alignas(16) glm::mat4 view;
    alignas(16) glm::mat4 proj;
  };

  void initWindow() {
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    // glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    // we enable window resizing
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    window =
        glfwCreateWindow(width, height, "Vulkan Learning", nullptr, nullptr);

    if (window == nullptr) {
      throw std::runtime_error("failed to create GLFW window");
    }

    glfwSetWindowUserPointer(window, this);
  }

  void initVulkan() {
    checkValidationLayerSupport();

    auto extensions = getRequiredExtensions();
    checkInstanceExtensionSupport(extensions);

    createInstance();
    setupDebugMessenger();

    createSurface();

    pickPhysicalDevice();
    createLogicalDevice();
    retrieveGraphicsQueue();

    createSwapChain();
    createImageViews();
    depthFormat = findDepthFormat();

    createShaderModules();
    createShaderStages();

    createDescriptorSetLayout();

    // stage 1: prepare graphics pipeline config
    createPipelineLayout();
    createFixedFunctionState();

    // stage 2: assemble and create pipeline
    createGraphicsPipeline();

    createCommandPool();
    createColorResources();
    createDepthResources();
    createTextureImage();
    createTextureImageView();
    createTextureSampler();
    loadModel();
    createVertexBuffer();
    createIndexBuffer();
    createUniformBuffers();
    createDescriptorPool();
    createDescriptorSets();
    createCommandBuffers();
    createSyncObjects();
  }

  void mainLoop() {
    while (!glfwWindowShouldClose(window)) {
      glfwPollEvents();

      drawFrame();
    }

    device.waitIdle();
  }

  void cleanup() {
    // ensure no gpu resource is still using our resources
    device.waitIdle();

    inFlightFences.clear();
    renderFinishedSemaphores.clear();
    presentCompleteSemaphores.clear();

    // unmap memory for uniform buffers
    for (auto &memory : uniformBuffersMemory) {
      memory.unmapMemory();
    }
    uniformBuffersMapped.clear();
    uniformBuffers.clear();
    uniformBuffersMemory.clear();

    // command resource
    commandBuffers.clear();
    commandPool = nullptr;

    indexBuffer = nullptr;
    indexBufferMemory = nullptr;

    // buffer destroyed before freeing memory
    vertexBuffer = nullptr;
    vertexBufferMemory = nullptr;

    textureSampler = nullptr;
    textureImageView = nullptr;

    textureImage = nullptr;
    textureImageMemory = nullptr;

    depthImageViews.clear();
    depthImages.clear();
    depthImageMemories.clear();

    // graphics pipeline resources
    graphicsPipeline = nullptr;
    pipelineLayout = nullptr;
    shaderModule = nullptr;

    // swapchain dependent resources
    cleanupSwapChain();

    surface = nullptr;

    textureImage = nullptr;
    textureImageMemory = nullptr;

    if (window != nullptr) {
      glfwDestroyWindow(window);
      window = nullptr;
    }
  }

  /*
   * swapChainImageViews -> each view refers to an image belonging to old
   * swapchain
   *renderFinishedSemaphores-> thier count is based on old swapchain image count
   * swapChainImages-> remove stored handles to old images
   * swapChain-> destroy swapchain itself
   */
  void cleanupSwapChain() {
    swapChainImageViews.clear();
    renderFinishedSemaphores.clear();
    swapChainImages.clear();
    swapChain = nullptr;

    /// same here, have to explicitly spcify the type
    swapChainSurfaceFormat = vk::SurfaceFormatKHR{};
    /// former swapchainExtent ={}-> ambiguity error here, ambiguous overload
    /// for ‘operator=’, have to explicitly specify the one i want
    swapChainExtent = vk::Extent2D{};

    colorImageView = nullptr;
    colorImage = nullptr;
    colorImageMemory = nullptr;
  }

  // check validation layer availability
  void checkValidationLayerSupport() {
    const std::vector<const char *> validationLayers = {
        "VK_LAYER_KHRONOS_validation"};

    auto availableLayers = context.enumerateInstanceLayerProperties();
    for (const char *required_layer : validationLayers) {
      bool found = false;

      for (const auto &layer : availableLayers) {
        if (strcmp(layer.layerName, required_layer) == 0) {
          found = true;
          break;
        }
      }

      if (!found) {
        throw std::runtime_error("Required validation layer is not available");
      }
    }
  }

  // obtain required instance extensions, extensions ads optional functionality
  // to vulkan
  std::vector<const char *> getRequiredExtensions() {
    uint32_t glfwExtensionCount = 0;

    // writes the number of extensions needed into our variable
    const char **glfwExtensions =
        glfwGetRequiredInstanceExtensions(&glfwExtensionCount);
    if (glfwExtensions == nullptr) {
      throw std::runtime_error("unable to get GLFW required vulkan extensions");
    }

    std::vector<const char *> extensions(glfwExtensions,
                                         glfwExtensions + glfwExtensionCount);
    extensions.push_back(
        VK_EXT_DEBUG_UTILS_EXTENSION_NAME); // our debug messenger

    return extensions;
  }

  // verify instance extension availability
  void checkInstanceExtensionSupport(
      const std::vector<const char *> &requiredExtensions) {
    auto availableExtensions = context.enumerateInstanceExtensionProperties();

    for (const char *requiredExtension : requiredExtensions) {
      bool found = false;
      for (const auto &extension : availableExtensions) {
        if (strcmp(extension.extensionName, requiredExtension) == 0) {
          found = true;
          break;
        }
      }

      if (!found) {
        throw std::runtime_error("required vulkan extension is not available");
      }
    }
  }

  // create vulkan instance
  void createInstance() {
    vk::ApplicationInfo appInfo{.pApplicationName = "Vulkan Learning",
                                .apiVersion = vk::ApiVersion13};

    const std::vector<const char *> validation_layers = {
        "VK_LAYER_KHRONOS_validation"};

    auto extensions = getRequiredExtensions();

    vk::DebugUtilsMessengerCreateInfoEXT debugCreateInfo =
        makeDebugMessengerCreateInfo();

    vk::InstanceCreateInfo createInfo{
        .pNext = &debugCreateInfo,
        .pApplicationInfo = &appInfo,
        .enabledLayerCount = static_cast<uint32_t>(validation_layers.size()),
        .ppEnabledLayerNames = validation_layers.data(),
        .enabledExtensionCount = static_cast<uint32_t>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data()};

    instance = vk::raii::Instance(context, createInfo);
  }

  void setupDebugMessenger() {
    vk::DebugUtilsMessengerCreateInfoEXT createInfo =
        makeDebugMessengerCreateInfo();
    debugMessenger = instance.createDebugUtilsMessengerEXT(createInfo);
  }

  // unsigned int not used coz it needs to represent two outcomes, valid queue
  // family index (0,1,2,..) or failure(-1)
  //   int32_t findGraphicsQueueFamily(const vk::raii::PhysicalDevice &gpu) {
  //     auto queueFamilies = gpu.getQueueFamilyProperties();
  //
  //     for (uint32_t i{0}; i < queueFamilies.size(); ++i) {
  //       const auto &queueFamily = queueFamilies[i];
  //
  //       bool supportsGraphics = static_cast<bool>(queueFamily.queueFlags &
  //                                                 vk::QueueFlagBits::eGraphics);
  //
  //       // check if queue family contains at least one queue
  //       bool hasQueues = queueFamily.queueCount > 0;
  //
  //       if (supportsGraphics && hasQueues) {
  //         return static_cast<int32_t>(i);
  //       }
  //     }
  //
  //     return -1;
  //   }

  QueueFamilyIndices findQueueFamilies(const vk::raii::PhysicalDevice &gpu) {
    QueueFamilyIndices indices;

    auto queueFamilies = gpu.getQueueFamilyProperties();

    for (uint32_t i{0}; i < queueFamilies.size(); ++i) {
      const auto &queueFamily = queueFamilies[i];

      if (queueFamily.queueCount == 0) {
        continue;
      }
      // does this family suppoort graphics
      bool supportGraphics = static_cast<bool>(queueFamily.queueFlags &
                                               vk::QueueFlagBits::eGraphics);
      // does this family support presentation
      bool supportPresentation =
          static_cast<bool>(gpu.getSurfaceSupportKHR(i, *surface));

      // a family must contain at least one queue
      // bool hasQueues = queueFamily.queueCount > 0;

      // support may belong to diff queue families
      if (supportGraphics) {
        indices.graphicsFamily = i;
      }
      if (supportPresentation) {
        indices.presentFamily = i;
      }

      if (indices.is_complete()) {
        break;
      }
    }

    return indices;
  }

  // check whether the GPU supports all the device extensions our application
  // needs
  bool checkDeviceExtensionSupport(const vk::raii::PhysicalDevice &gpu) {
    const std::vector<const char *> requiredExtensions = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    auto available_extensions = gpu.enumerateDeviceExtensionProperties();
    for (const char *required_extension : requiredExtensions) {
      bool found = false;
      for (const auto &extension : available_extensions) {
        if (strcmp(extension.extensionName, required_extension) == 0) {
          found = true;
          break;
        }
      }

      if (!found) {
        return false;
      }
    }

    return true;
  }

  // check physical device suitability

  bool isDeviceSuitable(const vk::raii::PhysicalDevice &gpu) {
    auto properties = gpu.getProperties();

    // Require Vulkan 1.3 or newer
    if (properties.apiVersion < VK_API_VERSION_1_3) {
      return false;
    }

    // Require a graphics-capable queue family
    QueueFamilyIndices indices = findQueueFamilies(gpu);

    if (!indices.is_complete()) {
      return false;
    }

    // Require swapchain extension support
    if (!checkDeviceExtensionSupport(gpu)) {
      return false;
    }

    vk::StructureChain<vk::PhysicalDeviceFeatures2,
                       vk::PhysicalDeviceVulkan11Features,
                       vk::PhysicalDeviceVulkan13Features,
                       vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>
        feature_chain;

    vkGetPhysicalDeviceFeatures2(
        static_cast<VkPhysicalDevice>(*gpu),
        reinterpret_cast<VkPhysicalDeviceFeatures2 *>(
            &feature_chain.get<vk::PhysicalDeviceFeatures2>()));

    // retrieve queried feature structures
    const auto &features11 =
        feature_chain.get<vk::PhysicalDeviceVulkan11Features>();
    const auto &features13 =
        feature_chain.get<vk::PhysicalDeviceVulkan13Features>();

    const auto &features2 = feature_chain.get<vk::PhysicalDeviceFeatures2>();
    if (!features2.features.samplerAnisotropy) {
      return false;
    }

    if (!features13.dynamicRendering) {
      return false;
    }

    if (!features13.synchronization2) {
      return false;
    }

    const auto &extendedFeatures =
        feature_chain.get<vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>();

    // Vulkan 1.1 feature
    if (!features11.shaderDrawParameters) {
      return false;
    }

    // Vulkan 1.3 feature
    if (!features13.dynamicRendering) {
      return false;
    }

    // extended dynamic state feature
    if (!extendedFeatures.extendedDynamicState) {
      return false;
    }

    return true;
  }

  // enumerate and select GPUs that pass our suitability checks
  void pickPhysicalDevice() {
    auto devices = instance.enumeratePhysicalDevices();

    if (devices.empty()) {
      throw std::runtime_error("No Vulkan-compatible GPU found");
    }

    for (auto &gpu : devices) {
      auto properties = gpu.getProperties();

      std::cout << "Found GPU: " << properties.deviceName << '\n';

      if (isDeviceSuitable(gpu)) {
        physicalDevice = std::move(gpu);

        // determine the max usable MultiSampling anti aliasiing count (MSAA)
        // for the selected physical device
        msaaSamples = getMaxUsableCount();
        std::cout << "Selected MSAA sample count is: "
                  << vk::to_string(msaaSamples) << "\n";

        // graphicsQueueFamilyIndex =
        //     static_cast<uint32_t>(findGraphicsQueueFamily(physicalDevice));

        queueFamilyIndices = findQueueFamilies(physicalDevice);

        std::cout << "Selected GPU: " << properties.deviceName << '\n';

        return;
      }
    }

    throw std::runtime_error("Failed to find a suitable GPU");
  }

  // create logical device
  void createLogicalDevice() {
    /*
     * queue priorities range from 0.0 = Lowest priority and 1.0 = Highest
     * priority
     */
    float queuePriority = 1.0f;

    std::vector<uint32_t> uniqueQueueFamilies = {
        *queueFamilyIndices.graphicsFamily};

    // if they belong to different families
    if (queueFamilyIndices.presentFamily != queueFamilyIndices.graphicsFamily) {
      uniqueQueueFamilies.push_back(*queueFamilyIndices.presentFamily);
    }

    std::vector<vk::DeviceQueueCreateInfo> queueCreateInfos;
    for (uint32_t family : uniqueQueueFamilies) {
      queueCreateInfos.push_back({.queueFamilyIndex = family,
                                  .queueCount = 1,
                                  .pQueuePriorities = &queuePriority});
    }

    // vk::DeviceQueueCreateInfo queueCreateInfo{
    //     .queueFamilyIndex = graphicsQueueFamilyIndex,
    //     .queueCount = 1,
    //     .pQueuePriorities = &queuePriority};

    vk::StructureChain<vk::PhysicalDeviceFeatures2,
                       vk::PhysicalDeviceVulkan11Features,
                       vk::PhysicalDeviceVulkan13Features,
                       vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>
        feature_chain;

    auto &features = feature_chain.get<vk::PhysicalDeviceFeatures2>().features;
    features.samplerAnisotropy = vk::True;
    features.sampleRateShading = vk::True;

    feature_chain.get<vk::PhysicalDeviceVulkan11Features>()
        .shaderDrawParameters = true;

    auto &features13 = feature_chain.get<vk::PhysicalDeviceVulkan13Features>();
    features13.dynamicRendering = true;
    features13.synchronization2 = true;

    feature_chain.get<vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>()
        .extendedDynamicState = true;

    const std::vector<const char *> deviceExtensions = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    vk::DeviceCreateInfo deviceCreateInfo{
        .pNext = &feature_chain.get<vk::PhysicalDeviceFeatures2>(),
        .queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size()),
        .pQueueCreateInfos = queueCreateInfos.data(),
        .enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size()),
        .ppEnabledExtensionNames = deviceExtensions.data()};

    device = vk::raii::Device(physicalDevice, deviceCreateInfo);
  }

  // retrieve the graphics queue we requested
  void retrieveGraphicsQueue() {
    graphicsQueue =
        vk::raii::Queue(device, *queueFamilyIndices.graphicsFamily, 0);
    presentationQueue =
        vk::raii::Queue(device, *queueFamilyIndices.presentFamily, 0);
  }

  void createSurface() {
    VkSurfaceKHR rawSurface = VK_NULL_HANDLE;

    if (glfwCreateWindowSurface(*instance, window, nullptr, &rawSurface) !=
        VK_SUCCESS) {
      throw std::runtime_error("failed to create window surface");
    }

    surface = vk::raii::SurfaceKHR(instance, rawSurface);
  }

  /// swap chain
  SwapChainSupportDetails
  querySwapChainSupport(const vk::raii::PhysicalDevice &gpu) {
    SwapChainSupportDetails details;
    details.capabilities = gpu.getSurfaceCapabilitiesKHR(*surface);
    details.formats = gpu.getSurfaceFormatsKHR(*surface);
    details.presentModes = gpu.getSurfacePresentModesKHR(*surface);

    return details;
  }

  // a choose surface format
  vk::SurfaceFormatKHR chooseSwapSurfaceFormat(
      const std::vector<vk::SurfaceFormatKHR> &availableFormats) {
    if (availableFormats.empty()) {
      throw std::runtime_error("No surface formats available");
    }
    for (const auto &availableFormat : availableFormats) {
      // sRGB encoding
      if (availableFormat.format == vk::Format::eB8G8R8A8Srgb &&
          availableFormat.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear) {
        return availableFormat;
      }
    }
    return availableFormats.front();
  }

  vk::PresentModeKHR
  chooseSwapPresentMode(const std::vector<vk::PresentModeKHR> &availableModes) {
    for (const auto &availableMode : availableModes) {
      // mailbox is a variation of fifo, Instead of blocking the application
      // when the queue is full, the images that are already queued are simply
      // replaced with the newer ones, this can reduce presentation latency
      if (availableMode == vk::PresentModeKHR::eMailbox) {
        return availableMode;
      }
    }
    // fallback to fifo, guaranteed to be available/supported
    return vk::PresentModeKHR::eFifo;
  }

  // choose swapchain extent -> extent is the resolution of the swap chain
  // images e.g 800x160
  vk::Extent2D
  chooseSwapExtent(const vk::SurfaceCapabilitiesKHR &capabilities) {
    if (capabilities.currentExtent.width !=
        std::numeric_limits<uint32_t>::max()) {
      return capabilities.currentExtent;
    }

    int frameBufferWidth = 0;
    int frameBufferHeight = 0;

    glfwGetFramebufferSize(window, &frameBufferWidth, &frameBufferHeight);
    if (frameBufferHeight <= 0 || frameBufferWidth <= 0) {
      throw std::runtime_error("invalid framebuffer dimensions");
    }

    return vk::Extent2D{
        .width = std::clamp(static_cast<uint32_t>(frameBufferWidth),
                            capabilities.minImageExtent.width,
                            capabilities.maxImageExtent.width),
        .height = std::clamp(static_cast<uint32_t>(frameBufferHeight),
                             capabilities.minImageExtent.height,
                             capabilities.maxImageExtent.height)};
  }

  // create the swapchain
  void createSwapChain() {
    SwapChainSupportDetails swapChainSupport =
        querySwapChainSupport(physicalDevice);
    if (swapChainSupport.formats.empty() ||
        swapChainSupport.presentModes.empty()) {
      throw std::runtime_error(
          "Swapchain has no usable surface formats or presentation modes");
    }

    vk::SurfaceFormatKHR surfaceFormat =
        chooseSwapSurfaceFormat(swapChainSupport.formats);

    vk::PresentModeKHR presentMode =
        chooseSwapPresentMode(swapChainSupport.presentModes);

    vk::Extent2D extent = chooseSwapExtent(swapChainSupport.capabilities);

    // choose number of swapchain images, requesting one more image than the
    // minimum
    //  gives the presentation system another image to work with, potentially
    //  reducing situations where rendering must wait for an image to become
    //  available, double/triple buffering kinda thing
    uint32_t imageCount = swapChainSupport.capabilities.minImageCount + 1;

    if (swapChainSupport.capabilities.maxImageCount > 0 &&
        imageCount > swapChainSupport.capabilities.maxImageCount) {

      imageCount = swapChainSupport.capabilities.maxImageCount;
    }

    if (!(swapChainSupport.capabilities.supportedUsageFlags &
          vk::ImageUsageFlagBits::eColorAttachment)) {
      throw std::runtime_error(
          "Surface does not support color attachment usage");
    }

    // Determine whether graphics and presentation use different families.
    std::array<uint32_t, 2> queueFamilyIndicesArray = {
        *queueFamilyIndices.graphicsFamily, *queueFamilyIndices.presentFamily};

    bool separateQueueFamilies =
        queueFamilyIndices.graphicsFamily != queueFamilyIndices.presentFamily;

    vk::SharingMode sharingMode = separateQueueFamilies
                                      ? vk::SharingMode::eConcurrent
                                      : vk::SharingMode::eExclusive;

    uint32_t queueFamilyIndexCount = separateQueueFamilies ? 2 : 0;

    const uint32_t *queueFamilyIndicesPointer =
        separateQueueFamilies ? queueFamilyIndicesArray.data() : nullptr;

    // Select a supported composite alpha mode.
    vk::CompositeAlphaFlagBitsKHR compositeAlpha =
        vk::CompositeAlphaFlagBitsKHR::eOpaque;

    const std::array<vk::CompositeAlphaFlagBitsKHR, 4>
        compositeAlphaCandidates = {
            vk::CompositeAlphaFlagBitsKHR::eOpaque,
            vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
            vk::CompositeAlphaFlagBitsKHR::ePostMultiplied,
            vk::CompositeAlphaFlagBitsKHR::eInherit};

    bool foundCompositeAlpha = false;

    for (auto candidate : compositeAlphaCandidates) {
      if (swapChainSupport.capabilities.supportedCompositeAlpha & candidate) {

        compositeAlpha = candidate;
        foundCompositeAlpha = true;
        break;
      }
    }

    if (!foundCompositeAlpha) {
      throw std::runtime_error("No supported composite alpha mode");
    }

    vk::SwapchainCreateInfoKHR createInfo{
        .surface = *surface,
        .minImageCount = imageCount,
        .imageFormat = surfaceFormat.format,
        .imageColorSpace = surfaceFormat.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage = vk::ImageUsageFlagBits::eColorAttachment,
        .imageSharingMode = sharingMode,
        .queueFamilyIndexCount = queueFamilyIndexCount,
        .pQueueFamilyIndices = queueFamilyIndicesPointer,
        .preTransform = swapChainSupport.capabilities.currentTransform,
        .compositeAlpha = compositeAlpha,
        .presentMode = presentMode,
        .clipped = VK_TRUE,
        .oldSwapchain = nullptr};

    swapChain = vk::raii::SwapchainKHR(device, createInfo);

    // Retrieve the images belonging to the swapchain.
    swapChainImages = swapChain.getImages();

    // Remember the choices we made.
    swapChainSurfaceFormat = surfaceFormat;
    swapChainExtent = extent;

    std::cout << "Swapchain created successfully\n";
    std::cout << "Image count: " << swapChainImages.size() << '\n';
    std::cout << "Extent: " << swapChainExtent.width << " x "
              << swapChainExtent.height << '\n';
  }

  vk::raii::ImageView createImageView(vk::Image image, vk::Format format,
                                      vk::ImageAspectFlags aspectFlags,
                                      uint32_t mipLevels) {
    vk::ImageViewCreateInfo viewInfo{
        .image = image,
        .viewType = vk::ImageViewType::e2D,
        .format = format,
        .subresourceRange = {.aspectMask = aspectFlags,
                             .baseMipLevel = 0,
                             .levelCount = mipLevels,
                             .baseArrayLayer = 0,
                             .layerCount = 1}};

    return vk::raii::ImageView(device, viewInfo);
  }

  void createImageViews() {
    assert(swapChainImageViews.empty());
    swapChainImageViews.reserve(swapChainImages.size());

    for (auto image : swapChainImages) {
      swapChainImageViews.emplace_back(
          createImageView(image, swapChainSurfaceFormat.format,
                          vk::ImageAspectFlagBits::eColor, 1));
    }

    std::cout << "Created " << swapChainImageViews.size()
              << " swapchain image views\n";
  }

  // function to read the SPIR-V file
  static std::vector<uint32_t> readFile(const std::string &filename) {
    // open file in binary mode and place cursor at the end
    std::ifstream file(filename, std::ios::ate | std::ios::binary);

    if (!file.is_open()) {
      throw std::runtime_error("failed to open shader file: " + filename);
    }

    const std::streamsize file_size = file.tellg();

    if (file_size <= 0) {
      throw std::runtime_error("shader file is empty/invalid file_size: " +
                               filename);
    }

    // spir-v must contain 32 bit words
    if (file_size % sizeof(uint32_t) != 0) {
      throw std::runtime_error("SPIR-V file size is not divisible by 4");
    }

    // alloc enough 32 bits(4 bytes) word to accomodate the binary
    std::vector<uint32_t> buffer(static_cast<std::size_t>(file_size) /
                                 sizeof(uint32_t));

    std::clog << "spir-v buffer size is: " << buffer.size() << std::endl;

    // move cursor back to the beginning
    file.seekg(0, std::ios::beg);

    // read binary into buffer, buffer.data() returns uint32_t* but
    // std::ifstream::read expects char*
    file.read(reinterpret_cast<char *>(buffer.data()), file_size);
    if (!file) {
      throw std::runtime_error("failed to read shader file: " + filename);
    }

    return buffer;
  }

  // create shader module, it will contain the compiled shader code in SPIR-V
  // form, that is what we will reference when creating the graphics pipeline
  [[nodiscard]]
  vk::raii::ShaderModule
  createShaderModule(const std::vector<uint32_t> &shader_code) const {
    vk::ShaderModuleCreateInfo createInfo{.codeSize = shader_code.size() *
                                                      sizeof(uint32_t),
                                          .pCode = shader_code.data()};

    return vk::raii::ShaderModule(device, createInfo);
  }

  // load and create shader module
  void createShaderModules() {
    // read compiled spir-v binary into memory
    auto shader_code = readFile(SHADER_SPV_PATH);
    shaderModule = createShaderModule(shader_code);
    std::cout << "shader module created successfully\n";
  }

  void createShaderStages() {
    shaderStages = {{{.stage = vk::ShaderStageFlagBits::eVertex,
                      .module = *shaderModule,
                      .pName = "vertMain"},
                     {.stage = vk::ShaderStageFlagBits::eFragment,
                      .module = *shaderModule,
                      .pName = "fragMain"}}};
  }

  // describes how shaders access resources
  void createPipelineLayout() {
    vk::PipelineLayoutCreateInfo createInfo{.setLayoutCount = 1,
                                            .pSetLayouts =
                                                &*descriptorSetLayout,
                                            .pushConstantRangeCount = 0};

    pipelineLayout = vk::raii::PipelineLayout(device, createInfo);
  }

  void createFixedFunctionState() {
    // describes how vertex records are arranged in memory
    vertexBindingDescription = Vertex::getBindingDescription();

    // describes the individual attributes inside each vertex
    vertexAttributeDescriptions = Vertex::getAttributeDescriptions();

    /// vertex-input --> describes how vertex data enters the pipeline
    /// we are not recieving vertex data from any vertex biffer for now
    /// our shader gets data thru SV_Vertex_ID
    vertexInputInfo = vk::PipelineVertexInputStateCreateInfo{
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vertexBindingDescription,
        .vertexAttributeDescriptionCount =
            static_cast<uint32_t>(vertexAttributeDescriptions.size()),
        .pVertexAttributeDescriptions = vertexAttributeDescriptions.data()};

    // input assembly state -> interpret the vertices as geometric primitves
    inputAssembly = vk::PipelineInputAssemblyStateCreateInfo{
        .topology = vk::PrimitiveTopology::eTriangleList,
        // determines whether a special index can terminate and restart input
        // assembly
        .primitiveRestartEnable = VK_FALSE};

    // viewport(defines how coordinates are mapped into the framebuffer) and
    // scissor
    //  both pointers will be nullptr coz we are gonna use dynamic state
    viewportState = vk::PipelineViewportStateCreateInfo{.viewportCount = 1,
                                                        .pViewports = nullptr,
                                                        .scissorCount = 1,
                                                        .pScissors = nullptr};

    // rasterization state--> converts geometric primitive into fragments
    rasterizer = vk::PipelineRasterizationStateCreateInfo{
        .depthClampEnable = VK_FALSE,
        .rasterizerDiscardEnable = VK_FALSE,
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eBack,
        .frontFace = vk::FrontFace::eCounterClockwise,
        .depthBiasEnable = VK_FALSE,
        .lineWidth = 1.0f};

    // multisampling state
    multisampling = vk::PipelineMultisampleStateCreateInfo{
        // disabling coz e1 is simple sample state
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
        .sampleShadingEnable = VK_FALSE,
        .minSampleShading = 1.0f,
        .pSampleMask = nullptr,
        .alphaToCoverageEnable = VK_FALSE,
        .alphaToOneEnable = VK_FALSE};

    // color blending state
    colorBlendAttachment = vk::PipelineColorBlendAttachmentState{
        .blendEnable = VK_FALSE,
        .colorWriteMask =
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
            vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA};

    colorBlending = vk::PipelineColorBlendStateCreateInfo{
        .logicOpEnable = VK_FALSE,
        .logicOp = vk::LogicOp::eCopy,
        .attachmentCount = 1,
        .pAttachments = &colorBlendAttachment};

    dynamicStates = {vk::DynamicState::eViewport, vk::DynamicState::eScissor};

    dynamicState = vk::PipelineDynamicStateCreateInfo{
        .dynamicStateCount = static_cast<uint32_t>(dynamicStates.size()),
        .pDynamicStates = dynamicStates.data()};

    std::cout << "Fixed-function state configured successfully\n";
  }

  void createGraphicsPipeline() {

    vk::PipelineDepthStencilStateCreateInfo depthStencil{
        .depthTestEnable = vk::True,
        .depthWriteEnable = vk::True,
        .depthCompareOp = vk::CompareOp::eLess,
        .depthBoundsTestEnable = vk::False,
        .stencilTestEnable = vk::False};

    vk::PipelineMultisampleStateCreateInfo multiSampling{
        .rasterizationSamples = msaaSamples,
        .sampleShadingEnable = vk::True,
        .minSampleShading = 0.2f};

    vk::StructureChain<vk::GraphicsPipelineCreateInfo,
                       // additional config for dynamic rendering
                       vk::PipelineRenderingCreateInfo>
        pipelineCreateInfoChain = {
            {// shader stages
             .stageCount = static_cast<uint32_t>(shaderStages.size()),
             .pStages = shaderStages.data(),

             // fixed func configs
             .pVertexInputState = &vertexInputInfo,
             .pInputAssemblyState = &inputAssembly,
             .pViewportState = &viewportState,
             .pRasterizationState = &rasterizer,
             .pMultisampleState = &multiSampling,
             .pDepthStencilState = &depthStencil,
             .pColorBlendState = &colorBlending,
             .pDynamicState = &dynamicState,

             .layout = *pipelineLayout,
             .renderPass = nullptr},
            {// dynamic rendering config
             .colorAttachmentCount = 1,
             .pColorAttachmentFormats = &swapChainSurfaceFormat.format,
             .depthAttachmentFormat = depthFormat}};

    // create graphics pipeline
    graphicsPipeline = vk::raii::Pipeline(
        device, nullptr,
        pipelineCreateInfoChain.get<vk::GraphicsPipelineCreateInfo>());

    std::cout << "Graphics pipeline created successfully\n";
  }

  void createCommandPool() {
    vk::CommandPoolCreateInfo poolInfo{
        .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
        .queueFamilyIndex = *queueFamilyIndices.graphicsFamily};
    commandPool = vk::raii::CommandPool(device, poolInfo);

    std::cout << "command pool created successfully\n";
  }

  /*
   * - ePrimary - can be submitted directly to a queue
   * - eSecondary - cannot be submitted directly, but can be executed from a
   * primary command buffer
   */
  void createCommandBuffers() {
    vk::CommandBufferAllocateInfo allocInfo{
        .commandPool = *commandPool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = MAX_FRAMES_IN_FLIGHT};

    commandBuffers = vk::raii::CommandBuffers(device, allocInfo);

    std::cout << "primary command buffer allocated successfully\n";
  }

  void createSyncObjects() {

    assert(presentCompleteSemaphores.empty() &&
           renderFinishedSemaphores.empty() && inFlightFences.empty());

    vk::SemaphoreCreateInfo semaphoreInfo{};
    vk::FenceCreateInfo fenceInfo{.flags = vk::FenceCreateFlagBits::eSignaled};

    // one semaphore for image acquisition
    // imageAvailableSemaphore = vk::raii::Semaphore(device, semaphoreInfo);

    // signals that rendering has finished and the swapchain image is ready for
    // presentation a render finished semaphore for every swapchain image
    // renderFinishedSemaphores.clear();

    // creste one semaphore for every image in the swapchain
    // one render finished semaphore per swapchain image, it is not defined by
    // frameIndex, but the swapchain image index
    createRenderFinishedSemaphores();

    // one image available semaphore and one fence per frame
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
      presentCompleteSemaphores.emplace_back(device, vk::SemaphoreCreateInfo{});
      inFlightFences.emplace_back(device, fenceInfo);
    }

    std::cout << "Synchronization objects created successfully\n";
  }

  void transitionImageLayout(vk::Image image, vk::ImageLayout oldLayout,
                             vk::ImageLayout newLayout,
                             vk::AccessFlags2 srcAccessMask,
                             vk::AccessFlags2 dstAccessMask,
                             vk::PipelineStageFlags2 srcStageMask,
                             vk::PipelineStageFlags2 dstStageMask,
                             vk::ImageAspectFlags image_aspect_flags) {
    auto &commandBuffer = commandBuffers[frameIndex];

    vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = srcStageMask,
        .srcAccessMask = srcAccessMask,

        .dstStageMask = dstStageMask,
        .dstAccessMask = dstAccessMask,

        .oldLayout = oldLayout,
        .newLayout = newLayout,

        // We are not transferring ownership between queue families
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,

        // which image are we transitioning
        .image = image,
        // an image can contain multiple mipmap levels, array layers and aspects
        //  this specifywhich portion of the image this barrier applies to
        .subresourceRange{.aspectMask = image_aspect_flags,
                          .baseMipLevel = 0,
                          .levelCount = 1,
                          .baseArrayLayer = 0,
                          .layerCount = 1}};

    vk::DependencyInfo dependencyInfo{.dependencyFlags = {},
                                      .imageMemoryBarrierCount = 1,
                                      .pImageMemoryBarriers = &barrier};

    commandBuffer.pipelineBarrier2(dependencyInfo);
  }

  void recordCommandBuffer(uint32_t imageIndex) {
    auto &commandBuffer = commandBuffers[frameIndex];

    commandBuffer.reset();

    commandBuffer.begin({});
    // transition swapchain image for rendering
    transitionImageLayout(swapChainImages[imageIndex],
                          vk::ImageLayout::eUndefined,
                          vk::ImageLayout::eColorAttachmentOptimal,
                          // no previous contents need to be preserved
                          {}, vk::AccessFlagBits2::eColorAttachmentWrite,
                          // no previous operation needs to be waited on, for
                          // the discarded contents
                          vk::PipelineStageFlagBits2::eNone,
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                          vk::ImageAspectFlagBits::eColor);

    // Transition the multisampled color image to
    // vk::ImageLayout::eColorAttachmentOptimal
    transitionImageLayout(*colorImage, vk::ImageLayout::eUndefined,
                          vk::ImageLayout::eColorAttachmentOptimal,
                          vk::AccessFlagBits2::eColorAttachmentWrite,
                          vk::AccessFlagBits2::eColorAttachmentWrite,
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                          vk::ImageAspectFlagBits::eColor);

    // Transition depth image to depth attachment layout
    transitionImageLayout(*depthImages[imageIndex], vk::ImageLayout::eUndefined,
                          vk::ImageLayout::eDepthAttachmentOptimal, {},
                          vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                          vk::PipelineStageFlagBits2::eNone,
                          vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                              vk::PipelineStageFlagBits2::eLateFragmentTests,
                          vk::ImageAspectFlagBits::eDepth);

    // Color attachment clear value
    vk::ClearValue clearColor{};
    clearColor.color =
        vk::ClearColorValue(std::array<float, 4>{0.0f, 0.0f, 0.0f, 1.0f});

    // Depth attachment clear value
    vk::ClearValue clearDepth{};
    clearDepth.depthStencil =
        vk::ClearDepthStencilValue{.depth = 1.0f, .stencil = 0};

    vk::RenderingAttachmentInfo colorAttachmentInfo{
        // actual multisampled attachment, geometry is rendered into this image
        .imageView = colorImageView,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        // vulkan combines the samples into one result. With average resolve,
        // the sample colors are averaged to produce the final pixel color
        .resolveMode = vk::ResolveModeFlagBits::eAverage,

        // destination of the resolve operation
        .resolveImageView = swapChainImageViews[imageIndex],
        // the swapchain image must be in the appropriate layout for the resolve
        // operation
        .resolveImageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = clearColor};

    vk::RenderingAttachmentInfo depthAttachmentInfo{
        .imageView = *depthImageViews[imageIndex],
        .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eDontCare,
        .clearValue = clearDepth};

    // rendering area description
    vk::RenderingInfo renderingInfo{
        .renderArea = vk::Rect2D{.offset{0, 0}, .extent = swapChainExtent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorAttachmentInfo,
        .pDepthAttachment = &depthAttachmentInfo};

    /// begin dynamic rendering
    commandBuffer.beginRendering(renderingInfo);

    // viewport config, vulkan y-axis orientation workaround, coz it is mapped
    // positive downward, inverting the y sign (projection matrix approach),
    // might affect..One common way to compensate is to flip the sign of the Y
    // scaling factor in the projection matrix (ubo.proj[1][1] *= -1;). That
    // works, but it also flips the handedness of the projection matrix, which
    // then requires flipping frontFace wherever back-face culling is enabled,
    // and can trip up anything downstream that assumes a standard right-handed
    // projection
    vk::Viewport viewport{
        // Setting y to the full height and height to its negative flips the Y
        // axis during the viewport transform
        .x = 0.0f,
        .y = static_cast<float>(swapChainExtent.height), // set y to full height
        .width = static_cast<float>(swapChainExtent.width),
        .height = -static_cast<float>(
            swapChainExtent.height), //-ve reverses the y direction
        .minDepth = 0.0f,
        .maxDepth = 1.0f};

    commandBuffer.setViewport(0, viewport);

    // scissor config
    vk::Rect2D scissor{.offset = {0, 0}, .extent = swapChainExtent};

    commandBuffer.setScissor(0, scissor);

    // bind graphics pipeline
    commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics,
                               *graphicsPipeline);

    commandBuffer.bindVertexBuffers(0, *vertexBuffer, vk::DeviceSize{0});

    // bind index buffer also
    // vk::IndexTypeValue<decltype(indices)::value_type>::value automatically
    // gives us the indices type, uint32_t for now, i could have just use this,
    // vk::IndexType::eUint32, but gatz try new stuff out
    commandBuffer.bindIndexBuffer(
        *indexBuffer, 0,
        vk::IndexTypeValue<decltype(indices)::value_type>::value);

    commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                                     *pipelineLayout, 0,
                                     *descriptorSets[frameIndex], nullptr);

    // draw triangle (we process 3 vertices and have one inctance)
    commandBuffer.drawIndexed(static_cast<uint32_t>(indices.size()), 1, 0, 0,
                              0);

    // finish dynamic rendering
    commandBuffer.endRendering();

    // transition image for presentation
    transitionImageLayout(
        swapChainImages[imageIndex], vk::ImageLayout::eColorAttachmentOptimal,
        vk::ImageLayout::ePresentSrcKHR,

        // prev operation wrote color attachment data
        vk::AccessFlagBits2::eColorAttachmentWrite,

        // presentation does not use a Vulkan shader access mask
        {},

        // Wait for color attachment writes.
        vk::PipelineStageFlagBits2::eColorAttachmentOutput,

        // No further Vulkan pipeline stage is required here.
        vk::PipelineStageFlagBits2::eNone, vk::ImageAspectFlagBits::eColor);

    // finish recording
    commandBuffer.end();
  }

  void drawFrame() {
    // we wait for any prev execution or submission
    vk::Result fenceResult =
        device.waitForFences(*inFlightFences[frameIndex], VK_TRUE, UINT64_MAX);

    if (fenceResult != vk::Result::eSuccess) {
      throw std::runtime_error("failed to wait for draw fence");
    }

    // acquire availbale swapchain image [structured binding]
    auto [acquireResult, imageIndex] = swapChain.acquireNextImage(
        UINT64_MAX, *presentCompleteSemaphores[frameIndex], nullptr);

    // if the swapchain is no longer compatible with the surface
    if (acquireResult == vk::Result::eErrorOutOfDateKHR) {
      recreateSwapchain();
      return;
    }

    if (acquireResult != vk::Result::eSuccess &&
        acquireResult != vk::Result::eSuboptimalKHR) {
      throw std::runtime_error("Failed to acquire swapchain image");
    }

    bool swapChainSubOptimal = acquireResult == vk::Result::eSuboptimalKHR;

    // update UBO belonging to this frame slot
    updateUniformBuffer(frameIndex);

    // resetting fence before submitting new gpu work
    device.resetFences(*inFlightFences[frameIndex]);
    // record commands for acquired image
    recordCommandBuffer(imageIndex);

    // prepare graphics queue subission
    vk::Semaphore waitSemaphores[] = {*presentCompleteSemaphores[frameIndex]};

    vk::PipelineStageFlags waitStages[] = {
        vk::PipelineStageFlagBits::eColorAttachmentOutput};

    vk::CommandBuffer buffersToSubmit[] = {*commandBuffers[frameIndex]};

    vk::Semaphore signalSemaphores[] = {*renderFinishedSemaphores[imageIndex]};

    vk::SubmitInfo submitInfo{.waitSemaphoreCount = 1,
                              .pWaitSemaphores = waitSemaphores,

                              .pWaitDstStageMask = waitStages,

                              .commandBufferCount = 1,
                              .pCommandBuffers = buffersToSubmit,

                              .signalSemaphoreCount = 1,
                              .pSignalSemaphores = signalSemaphores};

    // submit command buffer
    graphicsQueue.submit(submitInfo, *inFlightFences[frameIndex]);

    // prepare presetaion
    vk::SwapchainKHR swapChains[] = {*swapChain};

    uint32_t imageIndices[] = {imageIndex};

    vk::Semaphore presentWaitSemaphores[] = {
        *renderFinishedSemaphores[imageIndex]};

    vk::PresentInfoKHR presentInfo{.waitSemaphoreCount = 1,
                                   .pWaitSemaphores = presentWaitSemaphores,

                                   .swapchainCount = 1,
                                   .pSwapchains = swapChains,

                                   .pImageIndices = imageIndices};

    vk::Result presentResult = presentationQueue.presentKHR(presentInfo);

    // std::cout << "presentation result: " << vk::to_string(presentResult)
    //           << '\n';

    // does swapchain need recreation?
    bool shouldRecreateSwapchain =
        swapChainSubOptimal || presentResult == vk::Result::eSuboptimalKHR ||
        presentResult == vk::Result::eErrorOutOfDateKHR || framebufferResized;

    if (shouldRecreateSwapchain) {
      framebufferResized = false;
      recreateSwapchain();
    } else if (presentResult != vk::Result::eSuccess) {
      throw std::runtime_error("failed to present swapchain image: " +
                               vk::to_string(presentResult));
    }

    // advcance to next frame resource
    frameIndex = (frameIndex + 1) % MAX_FRAMES_IN_FLIGHT;
  }

  static void framebufferResizeCallback(GLFWwindow *window, int width,
                                        int height) {
    auto *app = reinterpret_cast<HelloTriangleApplication *>(
        glfwGetWindowUserPointer(window));

    app->framebufferResized = true;
  }

  /*
   * out of the 2 semaphores we currently have (present and render), only
   * renderFinishedSemaphores need to be recreated when the swapchain image
   * count changes because it is the one associated with swapchain(imageIndex)
   * while the presentation is associated with frameIndex
   */
  void createRenderFinishedSemaphores() {
    assert(renderFinishedSemaphores.empty());
    vk::SemaphoreCreateInfo semaphoreInfo{};

    for (std::size_t i{0}; i < swapChainImages.size(); ++i) {
      renderFinishedSemaphores.emplace_back(device, semaphoreInfo);
    }

    std::cout << "Created " << renderFinishedSemaphores.size()
              << " render finished semaphores\n";
  }

  void recreateSwapchain() {
    // minimized window can have a zero sized buffer
    // and the curr chooseSwapExtent() rejects it
    int framebufferWidth = 0;
    int framebufferHeight = 0;

    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);

    // we wait until the framebuffer has a valid size or the windo closes
    while ((framebufferWidth == 0 || framebufferHeight == 0) &&
           !glfwWindowShouldClose(window)) {
      glfwWaitEvents();

      glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    }

    // if app is closed while minimized
    if (glfwWindowShouldClose(window)) {
      return;
    }

    // remeber old fromat as our graphics pipeline depends on it
    const vk::Format oldFormat = swapChainSurfaceFormat.format;
    // ensure no gpu ops is still holding on to resources
    device.waitIdle();

    // swapchain dependants
    cleanupSwapChain();
    createSwapChain(); // create new swapchain according to new config
    createImageViews();
    createColorResources();
    createDepthResources();
    createRenderFinishedSemaphores();
    // dynamic rendering depends on the swapchain color format, we recreate if
    // only the format has changed
    if (oldFormat != swapChainSurfaceFormat.format) {
      graphicsPipeline = nullptr;
      createGraphicsPipeline();
    }
    std::cout << "swapchain recreation completed successfully\n";
  }

  // generic helper for buffer creation
  std::pair<vk::raii::Buffer, vk::raii::DeviceMemory>
  createBuffer(vk::DeviceSize size, vk::BufferUsageFlags usage,
               vk::MemoryPropertyFlags properties) {
    vk::BufferCreateInfo bufferInfo{
        // enough space to store every vertex
        .size = size,
        .usage = usage,                              // purpose -> vertex input
        .sharingMode = vk::SharingMode::eExclusive}; // used only by graphics
                                                     // queue, so, exclusive

    // create buffer
    vk::raii::Buffer buffer = vk::raii::Buffer(device, bufferInfo);

    vk::MemoryRequirements memRequirements = buffer.getMemoryRequirements();

    // mem req. query
    vk::MemoryAllocateInfo allocInfo{
        .allocationSize = memRequirements.size,
        .memoryTypeIndex =
            findMemoryType(memRequirements.memoryTypeBits, properties)};

    // alloc memory
    vk::raii::DeviceMemory bufferMemory(device, allocInfo);
    // bind mem
    buffer.bindMemory(bufferMemory, 0);

    // transfer ownership to the returned pair, vk::raii handles can't be
    // copied, to avoid duplication which may lead to double free bug
    return {std::move(buffer), std::move(bufferMemory)};
  }

  void createVertexBuffer() {
    const vk::DeviceSize bufferSize = sizeof(Vertex) * vertices.size();

    /// cpu accessible staging buffer -> Staging buffer: Used to transfer data
    /// from CPU-accessible memory to GPU-accessible memory
    auto [stagingBuffer, stagingBufferMemory] =
        createBuffer(bufferSize, vk::BufferUsageFlagBits::eTransferSrc,
                     vk::MemoryPropertyFlagBits::eHostVisible |
                         vk::MemoryPropertyFlagBits::eHostCoherent);

    /// map staging memory -> give CPU access to vulkan memory
    void *dataStaging = stagingBufferMemory.mapMemory(0, bufferSize);

    // copy vertex data into staging buffer -> put vertex data into the cpu mem
    std::memcpy(dataStaging, vertices.data(), bufferSize);

    // unmpa staging memory -> release the CPU mapping
    stagingBufferMemory.unmapMemory();

    // GPU oriented vertex buffer
    auto [newVertexBuffer, newVertexBufferMemory] =
        createBuffer(bufferSize,
                     vk::BufferUsageFlagBits::eVertexBuffer |
                         vk::BufferUsageFlagBits::eTransferDst,
                     vk::MemoryPropertyFlagBits::eDeviceLocal);

    vertexBuffer = std::move(newVertexBuffer);
    vertexBufferMemory = std::move(newVertexBufferMemory);

    // copy staging buffer into the final vertex buffer, can't use memcpy coz it
    // is a CPU operation
    copyBuffer(stagingBuffer, vertexBuffer, bufferSize);
  }

  void createIndexBuffer() {
    const vk::DeviceSize bufferSize = sizeof(indices[0]) * indices.size();

    auto [stagingBuffer, stagingBufferMemory] =
        createBuffer(bufferSize, vk::BufferUsageFlagBits::eTransferSrc,
                     vk::MemoryPropertyFlagBits::eHostVisible |
                         vk::MemoryPropertyFlagBits::eHostCoherent);

    // Map staging memory into CPU address space
    void *data = stagingBufferMemory.mapMemory(0, bufferSize);

    // Copy  index array into staging memory
    std::memcpy(data, indices.data(), bufferSize);

    stagingBufferMemory.unmapMemory();

    auto [newIndexBuffer, newIndexBufferMemory] =
        createBuffer(bufferSize,
                     vk::BufferUsageFlagBits::eIndexBuffer |
                         vk::BufferUsageFlagBits::eTransferDst,
                     vk::MemoryPropertyFlagBits::eDeviceLocal);

    // Transfer ownership
    indexBuffer = std::move(newIndexBuffer);
    indexBufferMemory = std::move(newIndexBufferMemory);

    // Copy staging data into the final index buffer
    copyBuffer(stagingBuffer, indexBuffer, bufferSize);
  }

  /*srcOffset->	Where to begin reading in the source buffer
   * dstOffset->	Where to begin writing in the destination buffer
   * size->	Number of bytes to copy */
  void copyBuffer(vk::raii::Buffer &sourceBuffer, vk::raii::Buffer &dstBuffer,
                  vk::DeviceSize size) {
    auto commandCopyBuffer = beginSimpleTimeCommands();

    // record the buffer copy
    commandCopyBuffer.copyBuffer(*sourceBuffer, *dstBuffer,
                                 vk::BufferCopy{0, 0, size});

    endSingleTimeCommands(std::move(commandCopyBuffer));
  }

  uint32_t findMemoryType(uint32_t typeFilter,
                          vk::MemoryPropertyFlags properties) {
    vk::PhysicalDeviceMemoryProperties memProperties =
        physicalDevice.getMemoryProperties();

    for (uint32_t i{0}; i < memProperties.memoryTypeCount; ++i) {
      const bool memTypeIsAllowed = (typeFilter & (1u << i)) != 0;
      const bool hasRequiredProperties =
          (memProperties.memoryTypes[i].propertyFlags & properties) ==
          properties;
      if (memTypeIsAllowed && hasRequiredProperties) {
        return i;
      }
    }

    throw std::runtime_error("failed to find suitable memory type");
  }

  std::pair<vk::raii::Image, vk::raii::DeviceMemory>
  createImage(uint32_t width, uint32_t height, uint32_t mipLevels,
              vk::SampleCountFlagBits numSamples, vk::Format format,
              vk::ImageTiling tiling, vk::ImageUsageFlags usage,
              vk::MemoryPropertyFlags properties) {
    vk::ImageCreateInfo imageInfo{.imageType = vk::ImageType::e2D,
                                  .format = format,
                                  .extent = {width, height, 1},
                                  .mipLevels = mipLevels,
                                  .arrayLayers = 1,
                                  .samples = numSamples,
                                  .tiling = tiling,
                                  .usage = usage,
                                  .sharingMode = vk::SharingMode::eExclusive,
                                  .initialLayout = vk::ImageLayout::eUndefined};

    vk::raii::Image image(device, imageInfo);
    vk::MemoryRequirements memRequirements = image.getMemoryRequirements();
    vk::MemoryAllocateInfo allocInfo{
        .allocationSize = memRequirements.size,
        .memoryTypeIndex =
            findMemoryType(memRequirements.memoryTypeBits, properties)};

    vk::raii::DeviceMemory imageMemory(device, allocInfo);
    image.bindMemory(imageMemory, 0);
    return {std::move(image), std::move(imageMemory)};
  }

  void createDescriptorSetLayout() {
    // describe the binding
    std::array<vk::DescriptorSetLayoutBinding, 2> bindings{
        {{.binding = 0,
          .descriptorType = vk::DescriptorType::eUniformBuffer,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eVertex},
         {.binding = 1,
          .descriptorType = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = 1,
          .stageFlags = vk::ShaderStageFlagBits::eFragment}}};

    // put binding into description layout structure
    vk::DescriptorSetLayoutCreateInfo layoutInfo{
        .bindingCount = static_cast<uint32_t>(bindings.size()),
        .pBindings = bindings.data()};

    // create vulkan layout desc object
    descriptorSetLayout = vk::raii::DescriptorSetLayout(device, layoutInfo);
  }

  void createUniformBuffers() {
    // one uniform buffer for each frame slot
    for (std::size_t i{0}; i < MAX_FRAMES_IN_FLIGHT; ++i) {
      vk::DeviceSize bufferSize = sizeof(UniformBufferObject);
      auto [buffer, bufferMem] =
          createBuffer(bufferSize, vk::BufferUsageFlagBits::eUniformBuffer,
                       vk::MemoryPropertyFlagBits::eHostVisible |
                           vk::MemoryPropertyFlagBits::eHostCoherent);
      uniformBuffers.emplace_back(std::move(buffer));
      uniformBuffersMemory.emplace_back(std::move(bufferMem));
      // maps the memory associated with the most recently added buffer memory
      // object
      uniformBuffersMapped.emplace_back(
          uniformBuffersMemory.back().mapMemory(0, bufferSize));
    }
  }

  /*
   * generate a new transformation every frame, write them into appropriate
   * buffer, to make the geometry spin around
   */
  void updateUniformBuffer(uint32_t current_frame) {
    static auto startTime = std::chrono::high_resolution_clock::now();
    auto currentTime = std::chrono::high_resolution_clock::now();
    float elapsed_time =
        std::chrono::duration<float>(currentTime - startTime).count();

    UniformBufferObject ubo{};

    // rotate 90 deg per sec, rotating along z axis
    ubo.model = glm::rotate(
        /*identity matrix*/ glm::mat4(1.0f), elapsed_time * glm::radians(90.0f),
        glm::vec3(0.0f, 0.0f, 1.0f));

    // we look at the geometry from above at a 45 degree angle
    ubo.view =
        glm::lookAt(glm::vec3(2.0f, 2.0f, 2.0f), glm::vec3(0.0f, 0.0f, 0.0f),
                    glm::vec3(0.0f, 0.0f, 1.0f));

    // perspective projection, obj farther away appear smaller
    ubo.proj = glm::perspective(
        glm::radians(45.0f),
        /*aspect ratio*/ static_cast<float>(swapChainExtent.width) /
            static_cast<float>(swapChainExtent.height),
        0.1f, 10.0f);

    std::memcpy(uniformBuffersMapped[current_frame], &ubo, sizeof(ubo));
  }

  void createDescriptorPool() {
    std::array<vk::DescriptorPoolSize, 2> poolSizes{
        {{.type = vk::DescriptorType::eUniformBuffer,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT},
         {.type = vk::DescriptorType::eCombinedImageSampler,
          .descriptorCount = MAX_FRAMES_IN_FLIGHT}}};

    vk::DescriptorPoolCreateInfo poolInfo{
        .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
        .maxSets = MAX_FRAMES_IN_FLIGHT,
        .poolSizeCount = static_cast<uint32_t>(poolSizes.size()),
        .pPoolSizes = poolSizes.data()};

    descriptorPool = vk::raii::DescriptorPool(device, poolInfo);
  }

  // alloc descriptor sets from the pool
  void createDescriptorSets() {
    std::vector<vk::DescriptorSetLayout> layouts(MAX_FRAMES_IN_FLIGHT,
                                                 *descriptorSetLayout);

    // alloc descriptor sets
    vk::DescriptorSetAllocateInfo allocInfo{
        .descriptorPool = *descriptorPool,
        .descriptorSetCount = static_cast<uint32_t>(layouts.size()),
        .pSetLayouts = layouts.data()};

    descriptorSets = device.allocateDescriptorSets(allocInfo);

    // configure descriptor in the sets
    for (std::size_t i{0}; i < MAX_FRAMES_IN_FLIGHT; ++i) {
      // UBO resource
      //  resources for a unified buffer descriptor must be specified
      //  here

      vk::DescriptorBufferInfo bufferInfo{.buffer = *uniformBuffers[i],
                                          .offset = 0,
                                          .range = sizeof(UniformBufferObject)};

      //(TEXTURE RESOURCE) resources for a combined image sampler structure must
      // be specified here
      vk::DescriptorImageInfo imageInfo{
          .sampler = *textureSampler,
          .imageView = *textureImageView,
          .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal};

      std::array<vk::WriteDescriptorSet, 2> descriptorWrites{
          {{.dstSet = *descriptorSets[i],
            .dstBinding = 0,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eUniformBuffer,
            .pBufferInfo = &bufferInfo},
           {.dstSet = *descriptorSets[i],
            .dstBinding = 1,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = &imageInfo}}};

      device.updateDescriptorSets(descriptorWrites, {});
    }
  }

  // begin a one time command buffer
  vk::raii::CommandBuffer beginSimpleTimeCommands() {
    vk::CommandBufferAllocateInfo allocInfo{
        .commandPool = *commandPool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1};
    auto commandBuffers = device.allocateCommandBuffers(allocInfo);
    vk::raii::CommandBuffer commandBuffer = std::move(commandBuffers.front());
    vk::CommandBufferBeginInfo beginInfo{
        .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit};

    commandBuffer.begin(beginInfo);

    return commandBuffer;
  }

  // end and submit a one time command buffer
  void endSingleTimeCommands(vk::raii::CommandBuffer &&commandBuffer) {
    commandBuffer.end();
    vk::SubmitInfo submitInfo{.commandBufferCount = 1,
                              .pCommandBuffers = &*commandBuffer};
    graphicsQueue.submit(submitInfo, nullptr);
    graphicsQueue.waitIdle();
  }

  void transitionTextureImageLayout(vk::raii::CommandBuffer &commandBuffer,
                                    const vk::raii::Image &image,
                                    vk::ImageLayout oldLayout,
                                    vk::ImageLayout newLayout,
                                    uint32_t mipLevels) {
    vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = {},
        .srcAccessMask = {},
        .dstStageMask = {},
        .dstAccessMask = {},
        .oldLayout = oldLayout,
        .newLayout = newLayout,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = *image,
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .baseMipLevel = 0,
                             .levelCount = mipLevels,
                             .baseArrayLayer = 0,
                             .layerCount = 1}};

    // (undefined to transfer destination) -> if there is no previous image
    // operation whose result we need to preserve, the destination operation is
    // a transfer write
    if (oldLayout == vk::ImageLayout::eUndefined &&
        newLayout == vk::ImageLayout::eTransferDstOptimal) {
      barrier.srcStageMask = vk::PipelineStageFlagBits2::eNone;
      barrier.srcAccessMask = {};
      barrier.dstStageMask = vk::PipelineStageFlagBits2::eTransfer;
      barrier.dstAccessMask = vk::AccessFlagBits2::eTransferWrite;
    } /*shouldn't read while writing,, nThe source stage and access mask
         describe the previous operation, the destination stage and access mask
         describe the operation that must wait*/
    else if (oldLayout == vk::ImageLayout::eTransferDstOptimal &&
             newLayout == vk::ImageLayout::eShaderReadOnlyOptimal) {
      barrier.srcStageMask = vk::PipelineStageFlagBits2::eTransfer;
      barrier.srcAccessMask = vk::AccessFlagBits2::eTransferWrite;
      barrier.dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader;
      barrier.dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead;
    } else {
      throw std::invalid_argument(
          "unsupported texture image layout transition");
    }
    vk::DependencyInfo dependencyInfo{.dependencyFlags = {},
                                      .imageMemoryBarrierCount = 1,
                                      .pImageMemoryBarriers = &barrier};

    commandBuffer.pipelineBarrier2(dependencyInfo);
  }

  void copyBufferToImage(vk::raii::CommandBuffer &commandBuffer,
                         const vk::raii::Buffer &buffer,
                         const vk::raii::Image &image, uint32_t width,
                         uint32_t height) {
    vk::BufferImageCopy region{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,

        .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .mipLevel = 0,
                             .baseArrayLayer = 0,
                             .layerCount = 1},

        .imageOffset = {0, 0, 0},
        .imageExtent = {width, height, 1}};

    commandBuffer.copyBufferToImage(
        *buffer, *image, vk::ImageLayout::eTransferDstOptimal, region);
  }

  void createTextureImage() {
    int texWidth = 0;
    int texHeight = 0;
    int texChannels = 0;

    // stbi_uc *rawPixels = stbi_load("textures/textures.jpg", &texWidth,
    //                                &texHeight, &texChannels, STBI_rgb_alpha);

    stbi_uc *rawPixels = stbi_load(TEXTURE_PATH.c_str(), &texWidth, &texHeight,
                                   &texChannels, STBI_rgb_alpha);

    /// say we have texture 1024x512, max gives 1024, log(1024) base 2 is 10,
    /// add 1 = 11, as we know, level 0 is the original texture, so the 1 is
    /// added so that the original image has a mip level
    mipLevels = static_cast<uint32_t>(
                    std::floor(std::log2(std::max(texWidth, texHeight)))) +
                1;

    if (!rawPixels) {
      throw std::runtime_error("failed to load texture image");
    }

    // auto release the loaded CPU pixel array
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        rawPixels, stbi_image_free);

    if (texWidth <= 0 || texHeight <= 0) {
      throw std::runtime_error("texture has invalid dimensions");
    }

    const vk::DeviceSize imageSize = static_cast<vk::DeviceSize>(texWidth) *
                                     static_cast<vk::DeviceSize>(texHeight) * 4;

    std::cout << "Texture dimensions: " << texWidth << " x " << texHeight
              << '\n';

    std::cout << "Texture size: " << imageSize << " bytes\n";

    // CPU-accessible staging buffer
    auto [stagingBuffer, stagingBufferMemory] =
        createBuffer(imageSize, vk::BufferUsageFlagBits::eTransferSrc,
                     vk::MemoryPropertyFlagBits::eHostVisible |
                         vk::MemoryPropertyFlagBits::eHostCoherent);

    // mapping its memory into the CPU address space
    void *data = stagingBufferMemory.mapMemory(0, imageSize);

    // copy  loaded pixels into the staging buffer
    std::memcpy(data, pixels.get(), static_cast<std::size_t>(imageSize));
    stagingBufferMemory.unmapMemory();
    // cpu pixel arr is no longer needed
    pixels.reset();

    // Create GPU texture image
    auto [image, imageMemory] = createImage(
        static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight),
        mipLevels, vk::SampleCountFlagBits::e1, vk::Format::eR8G8B8A8Srgb,
        vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eTransferSrc |
            vk::ImageUsageFlagBits::eTransferDst |
            vk::ImageUsageFlagBits::eSampled,
        vk::MemoryPropertyFlagBits::eDeviceLocal);

    textureImage = std::move(image);
    textureImageMemory = std::move(imageMemory);

    // record upload operation
    auto commandBuffer = beginSimpleTimeCommands();

    // prepare image to recieve transfer data
    transitionTextureImageLayout(
        commandBuffer, textureImage, vk::ImageLayout::eUndefined,
        vk::ImageLayout::eTransferDstOptimal, mipLevels);
    // copy staging buffer pixels into the image
    copyBufferToImage(commandBuffer, stagingBuffer, textureImage,
                      static_cast<uint32_t>(texWidth),
                      static_cast<uint32_t>(texHeight));

    // // Prepare the image for fragment shader sampling
    // transitionTextureImageLayout(commandBuffer, textureImage,
    //                              vk::ImageLayout::eTransferDstOptimal,
    //                              vk::ImageLayout::eShaderReadOnlyOptimal);

    generateMipmaps(commandBuffer, textureImage, vk::Format::eR8G8B8A8Srgb,
                    texWidth, texHeight, mipLevels);

    // Submit and wait for upload to finish
    endSingleTimeCommands(std::move(commandBuffer));

    std::cout << "Texture image uploaded successfully\n";
  }

  void createTextureImageView() {
    textureImageView =
        createImageView(*textureImage, vk::Format::eR8G8B8A8Srgb,
                        vk::ImageAspectFlagBits::eColor, mipLevels);
  }

  void createTextureSampler() {
    vk::PhysicalDeviceProperties properties = physicalDevice.getProperties();

    /*The magFilter and minFilter fields specify how to interpolate texels that
     * are magnified or minified. Magnification concerns the oversampling
     * problem describes above, and minification concerns undersampling. */
    vk::SamplerCreateInfo samplerInfo{
        .magFilter = vk::Filter::eLinear,
        .minFilter = vk::Filter::eLinear,

        .mipmapMode = vk::SamplerMipmapMode::eLinear,

        .addressModeU = vk::SamplerAddressMode::eRepeat,
        .addressModeV = vk::SamplerAddressMode::eRepeat,
        .addressModeW = vk::SamplerAddressMode::eRepeat,
        .mipLodBias = 0.0f,

        // Anisotropic filtering helps preserve texture detail when a surface is
        // viewed at an oblique angle
        .anisotropyEnable = vk::True,
        .maxAnisotropy = properties.limits.maxSamplerAnisotropy,

        .compareEnable = vk::False,
        .compareOp = vk::CompareOp::eAlways,

        .minLod = 0.0f,
        .maxLod = vk::LodClampNone,

        .borderColor = vk::BorderColor::eIntOpaqueBlack,

        // we want normalized texture coordinates U: 0.0 to 1.0
        // V: 0.0 to 1.0
        .unnormalizedCoordinates = vk::False};

    textureSampler = vk::raii::Sampler(device, samplerInfo);
  }

  // does this physical device support this format for the particular image
  // operation we want?
  vk::Format findSupportedFormat(const std::vector<vk::Format> &candidates,
                                 vk::ImageTiling tiling,
                                 vk::FormatFeatureFlagBits features) {
    for (const auto format : candidates) {
      vk::FormatProperties props = physicalDevice.getFormatProperties(format);
      if (((tiling == vk::ImageTiling::eLinear) &&
           ((props.linearTilingFeatures & features) == features)) ||

          ((tiling == vk::ImageTiling::eOptimal) &&
           ((props.optimalTilingFeatures & features) == features))) {

        return format;
      }
    }

    throw std::runtime_error("failed to find supported format");
  }

  /*
   *  helper function to select a format with a depth component that supports
   * usage as depth attachment
   * --> candidates <-- ||--> Try 32-bit floating-point depth. If unsupported,
   * try 32-bit depth plus stencil. If unsupported, try 24-bit depth plus
   * stencil.Return the first format supporting depth attachment usage.
   */
  vk::Format findDepthFormat() {
    return findSupportedFormat(
        {vk::Format::eD32Sfloat, vk::Format::eD32SfloatS8Uint,
         vk::Format::eD24UnormS8Uint},
        vk::ImageTiling::eOptimal,
        vk::FormatFeatureFlagBits::eDepthStencilAttachment);
  }

  void createDepthResources() {
    depthImages.clear();
    depthImageMemories.clear();
    depthImageViews.clear();

    for (size_t i = 0; i < swapChainImages.size(); ++i) {
      auto [image, memory] =
          createImage(swapChainExtent.width, swapChainExtent.height, 1,
                      msaaSamples, depthFormat, vk::ImageTiling::eOptimal,
                      vk::ImageUsageFlagBits::eDepthStencilAttachment,
                      vk::MemoryPropertyFlagBits::eDeviceLocal);

      depthImages.emplace_back(std::move(image));
      depthImageMemories.emplace_back(std::move(memory));

      depthImageViews.emplace_back(
          createImageView(*depthImages.back(), depthFormat,
                          vk::ImageAspectFlagBits::eDepth, 1));
    }
  }

  void loadModel() {
    // Stores the model's vertex attributes: positions, normals and texture
    // coordinates
    tinyobj::attrib_t attrib;

    // Stores the model's separate objects and their mesh faces
    std::vector<tinyobj::shape_t> shapes;
    // Stores material definitions from the OBJ file
    std::vector<tinyobj::material_t> materials;
    // warnings produced during loading
    std::string warn;
    // errors produced during loading
    std::string err;

    if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err,
                          MODEL_PATH.c_str())) {
      throw std::runtime_error(warn + err);
    }
    // LoadObj triangulates faces by default, LoadObj has an optional parameter
    // to automatically triangulate such faces, which is enabled by default
    // The triangulation feature has already made sure that there are three
    // vertices per face, so we can now directly iterate over the vertices and
    // dump them straight into our vertices vector

    // this for vertex deduplication
    std::unordered_map<Vertex, int> unique_vertices{};
    for (const auto &shape : shapes) {
      for (const auto &index : shape.mesh.indices) {
        Vertex vertex{};

        vertex.pos = {attrib.vertices[3 * index.vertex_index + 0],
                      attrib.vertices[3 * index.vertex_index + 1],
                      attrib.vertices[3 * index.vertex_index + 2]};

        // without 1-attrib.texcoords, the texture looks wobbly, because,The OBJ
        // format assumes a coordinate system where a vertical coordinate of 0
        // means the bottom of the image, however we’ve uploaded our image into
        // Vulkan in a top to bottom orientation where 0 means the top of the
        // image. we solve this by flipping the vertical component of the
        // texture coordinates
        vertex.texCoord = {attrib.texcoords[2 * index.texcoord_index + 0],
                           1.0f -
                               attrib.texcoords[2 * index.texcoord_index + 1]};

        vertex.color = {1.0f, 1.0f, 1.0f};

        // vertices.push_back(vertex);
        // indices.push_back(static_cast<uint32_t>(indices.size()));

        auto [it, inserted] = unique_vertices.insert(
            {vertex, static_cast<uint32_t>(vertices.size())});

        if (inserted) {
          vertices.push_back(vertex);
        }
        indices.push_back(it->second);
      }
    }
    std::cout << "vertices size: " << vertices.size() << "\n";
  }

  void generateMipmaps(vk::raii::CommandBuffer &commandBuffer,
                       vk::raii::Image &image, vk::Format imageFormat,
                       int32_t texWidth, int32_t texHeight,
                       uint32_t mipLevels) {

    vk::FormatProperties formatProperties =
        physicalDevice.getFormatProperties(imageFormat);

    if (!(formatProperties.optimalTilingFeatures &
          vk::FormatFeatureFlagBits::eSampledImageFilterLinear)) {
      throw std::runtime_error("texture image format does not suppot blitting");
    }

    vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eTransfer,
        .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eTransfer,
        .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
        .oldLayout = vk::ImageLayout::eTransferDstOptimal,
        .newLayout = vk::ImageLayout::eTransferSrcOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = image,
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .baseMipLevel = 0,
                             .levelCount = 1,
                             .baseArrayLayer = 0,
                             .layerCount =
                                 1}}; // the barrier affects one mip level

    // packages the image barrier into a vk::DependencyInfo and records it
    auto applyBarrier = [&](const vk::ImageMemoryBarrier2 &imageBarrier) {
      vk::DependencyInfo dependencyInfo{.imageMemoryBarrierCount = 1,
                                        .pImageMemoryBarriers = &imageBarrier};
      commandBuffer.pipelineBarrier2(dependencyInfo);
    };

    // represent dim of current source mip level
    int32_t mipWidth = texWidth;
    int32_t mipHeight = texHeight;
    // start at 1 , coz mipLevel 0 already contains the original texture
    for (uint32_t i{1}; i < mipLevels; ++i) {
      // The previous mip level becomes the source
      barrier.subresourceRange.baseMipLevel = i - 1;

      barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
      barrier.newLayout = vk::ImageLayout::eTransferSrcOptimal;

      barrier.srcStageMask = vk::PipelineStageFlagBits2::eTransfer;
      barrier.srcAccessMask = vk::AccessFlagBits2::eTransferWrite;

      barrier.dstStageMask = vk::PipelineStageFlagBits2::eTransfer;
      barrier.dstAccessMask = vk::AccessFlagBits2::eTransferRead;

      applyBarrier(barrier);

      // /describe regions that will be used for the blitting operation
      vk::ImageBlit imageBlit{
          // source regions
          .srcSubresource{.aspectMask = vk::ImageAspectFlagBits::eColor,
                          .mipLevel = i - 1, // prev miplevel is the src
                          .baseArrayLayer = 0,
                          .layerCount = 1},
          // src offsets, defines entire source region
          .srcOffsets =
              std::array<vk::Offset3D, 2>{vk::Offset3D{0, 0, 0},
                                          vk::Offset3D{mipWidth, mipHeight, 1}},

          .dstSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .mipLevel = i, // dst miplevel
                             .baseArrayLayer = 0,
                             .layerCount = 1},

          // defines destination region as half the dimension
          .dstOffsets = std::array<vk::Offset3D, 2>{
              vk::Offset3D{0, 0, 0},
              vk::Offset3D{mipWidth > 1 ? mipWidth / 2 : 1,
                           mipHeight > 1 ? mipHeight / 2 : 1, 1}}};

      // we record the operation
      // we pass the image twice, coz,the source and destination are different
      // mip levels of the same Vulkan image
      commandBuffer.blitImage(image, vk::ImageLayout::eTransferSrcOptimal,
                              image, vk::ImageLayout::eTransferDstOptimal,
                              imageBlit, vk::Filter::eLinear);

      // transition previous mip level to shader readable layout
      barrier.oldLayout = vk::ImageLayout::eTransferSrcOptimal;
      barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

      barrier.srcStageMask = vk::PipelineStageFlagBits2::eTransfer;
      barrier.srcAccessMask = vk::AccessFlagBits2::eTransferRead;

      barrier.dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader;
      barrier.dstAccessMask = vk::AccessFlagBits2::eShaderRead;

      applyBarrier(barrier);

      // update dimensions for next iteration
      if (mipWidth > 1) {
        mipWidth /= 2;
      }
      if (mipHeight > 1) {
        mipHeight /= 2;
      }
    }

    // transition to final mip level
    // TRANSFER_DST -> SHADER_READ_ONLY
    barrier.subresourceRange.baseMipLevel = mipLevels - 1;

    barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
    barrier.newLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

    barrier.srcStageMask = vk::PipelineStageFlagBits2::eTransfer;
    barrier.srcAccessMask = vk::AccessFlagBits2::eTransferWrite;

    barrier.dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader;
    barrier.dstAccessMask = vk::AccessFlagBits2::eShaderRead;

    applyBarrier(barrier);
  }

  vk::SampleCountFlagBits getMaxUsableCount() {
    vk::PhysicalDeviceProperties properties = physicalDevice.getProperties();

    // a nit remain set only if it supports both color and depth attachments
    vk::SampleCountFlags counts =
        properties.limits.framebufferColorSampleCounts &
        properties.limits.framebufferDepthSampleCounts;

    if (counts & vk::SampleCountFlagBits::e64)
      return vk::SampleCountFlagBits::e64;
    if (counts & vk::SampleCountFlagBits::e32)
      return vk::SampleCountFlagBits::e32;
    if (counts & vk::SampleCountFlagBits::e16)
      return vk::SampleCountFlagBits::e16;
    if (counts & vk::SampleCountFlagBits::e8)
      return vk::SampleCountFlagBits::e8;
    if (counts & vk::SampleCountFlagBits::e4)
      return vk::SampleCountFlagBits::e4;
    if (counts & vk::SampleCountFlagBits::e2)
      return vk::SampleCountFlagBits::e2;

    return vk::SampleCountFlagBits::e1;
  }

  void createColorResources() {
    vk::Format colorFormat = swapChainSurfaceFormat.format;
    std::tie(colorImage, colorImageMemory) =
        createImage(swapChainExtent.width, swapChainExtent.height, 1,
                    msaaSamples, colorFormat, vk::ImageTiling::eOptimal,
                    vk::ImageUsageFlagBits::eTransientAttachment |
                        vk::ImageUsageFlagBits::eColorAttachment,
                    vk::MemoryPropertyFlagBits::eDeviceLocal);

    colorImageView = createImageView(colorImage, colorFormat,
                                     vk::ImageAspectFlagBits::eColor, 1);
  }
};

int main() {
  try {
    HelloTriangleApplication app;
    app.run();
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
