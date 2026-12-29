#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
// coz RAII functions treat eErrorOutOfDateKHR as an error and may
// throw an exception instead of returning the result
#define VULKAN_HPP_HANDLE_ERROR_OUT_OF_DATE_AS_SUCCESS

// TO use C++ 20 designated initializers for vulkan structures, must be defined
// before including the vulkan-hpp headers
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <fstream>
#include <ios>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <sys/types.h>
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
#include "vulkan/vulkan_raii.hpp"
#include <cstdlib>
#include <exception>
#include <glm/glm.hpp>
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
  glm::vec2 pos;
  glm::vec3 color;

  static vk::VertexInputBindingDescription getBindingDescription() {
    return {.binding = 0,
            .stride = sizeof(Vertex),
            .inputRate = vk::VertexInputRate::eVertex};
  }

  static std::array<vk::VertexInputAttributeDescription, 2>
  getAttributeDescriptions() {
    /// shader input {inPosition, inColor}=(0,1)
    return {{{.location = 0,
              .binding = 0,
              .format = vk::Format::eR32G32Sfloat,
              .offset = offsetof(Vertex, pos)},

             {.location = 1,
              .binding = 0,
              .format = vk::Format::eR32G32B32Sfloat,
              .offset = offsetof(Vertex, color)}}};
  }
};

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

  // graphics pipeline layout
  vk::raii::PipelineLayout pipelineLayout = nullptr;
  vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
  vk::VertexInputBindingDescription vertexBindingDescription{};
  std::array<vk::VertexInputAttributeDescription, 2>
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

  /// device buffer
  vk::raii::Buffer vertexBuffer = nullptr;
  vk::raii::DeviceMemory vertexBufferMemory = nullptr;

  uint32_t frameIndex = 0;
  bool framebufferResized = false;

  /// interleaved storage approach
  /// the planar approach stores by group -> like colors together and positions
  /// together
  const std::vector<Vertex> vertices = {{{0.0f, -0.5f}, {1.0f, 0.0f, 0.0f}},
                                        {{0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}},
                                        {{-0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}};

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

  void initWindow() {
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    // glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    // we enable window resizing
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    window =
        glfwCreateWindow(width, height, "Vulkan Learning", nullptr, nullptr);

    glfwSetWindowUserPointer(window, this);

    if (window == nullptr) {
      throw std::runtime_error("failed to create GLFW window");
    }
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

    createShaderModules();
    createShaderStages();

    // stage 1: prepare graphics pipeline config
    createPipelineLayout();
    createFixedFunctionState();

    // stage 2: assemble and create pipeline
    createGraphicsPipeline();

    createCommandPool();
    createVertexBuffer();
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

    // command resource
    commandBuffers.clear();
    commandPool = nullptr;

    // buffer destroyed before freeing memory
    vertexBuffer = nullptr;
    vertexBufferMemory = nullptr;

    // graphics pipeline resources
    graphicsPipeline = nullptr;
    pipelineLayout = nullptr;
    shaderModule = nullptr;

    // swapchain dependent resources
    cleanupSwapChain();

    surface = nullptr;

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

    //     vk::PhysicalDeviceVulkan11Features features11;
    //     vk::PhysicalDeviceVulkan13Features features13;
    //
    //     vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT extendedFeatures{};
    //
    //     vk::PhysicalDeviceFeatures2 features2{};
    //
    //     // construct feature query chain
    //     features2.pNext = &features11;
    //     features11.pNext = &features13;
    //     features13.pNext = &extendedFeatures;
    //
    //     // query all them features in a single call
    //     vkGetPhysicalDeviceFeatures2(
    //         static_cast<VkPhysicalDevice>(*gpu),
    //         reinterpret_cast<VkPhysicalDeviceFeatures2 *>(&features2));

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

  void createImageViews() {
    swapChainImageViews.clear();

    for (vk::Image image : swapChainImages) {
      vk::ImageViewCreateInfo createInfo{
          .image = image,
          .viewType = vk::ImageViewType::e2D,
          .format = swapChainSurfaceFormat.format,

          .components =
              vk::ComponentMapping{.r = vk::ComponentSwizzle::eIdentity,
                                   .g = vk::ComponentSwizzle::eIdentity,
                                   .b = vk::ComponentSwizzle::eIdentity,
                                   .a = vk::ComponentSwizzle::eIdentity},

          .subresourceRange = vk::ImageSubresourceRange{
              .aspectMask = vk::ImageAspectFlagBits::eColor,
              .baseMipLevel = 0,
              .levelCount = 1,
              .baseArrayLayer = 0,
              .layerCount = 1}};

      swapChainImageViews.emplace_back(device, createInfo);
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
    vk::PipelineLayoutCreateInfo createInfo{};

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
        .cullMode = vk::CullModeFlagBits::eNone,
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
             .pMultisampleState = &multisampling,
             .pColorBlendState = &colorBlending,
             .pDynamicState = &dynamicState,

             .layout = *pipelineLayout,
             .renderPass = nullptr},
            {// dynamic rendering config
             .colorAttachmentCount = 1,
             .pColorAttachmentFormats = &swapChainSurfaceFormat.format}};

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

  void transitionImageLayout(uint32_t imageIndex, vk::ImageLayout oldLayout,
                             vk::ImageLayout newLayout,
                             vk::AccessFlags2 srcAccessMask,
                             vk::AccessFlags2 dstAccessMask,
                             vk::PipelineStageFlags2 srcStageMask,
                             vk::PipelineStageFlags2 dstStageMask) {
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
        .image = swapChainImages[imageIndex],
        // an image can contain multiple mipmap levels, array layers and aspects
        //  this specifywhich portion of the image this barrier applies to
        .subresourceRange{.aspectMask = vk::ImageAspectFlagBits::eColor,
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
    transitionImageLayout(imageIndex, vk::ImageLayout::eUndefined,
                          vk::ImageLayout::eColorAttachmentOptimal,
                          // no previous contents need to be preserved
                          {}, vk::AccessFlagBits2::eColorAttachmentWrite,
                          // no previous operation needs to be waited on, for
                          // the discarded contents
                          vk::PipelineStageFlagBits2::eNone,
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput);

    // color attachment description
    vk::ClearValue clearValue{};
    clearValue.color =
        vk::ClearColorValue(std::array<float, 4>{0.0f, 0.0f, 0.0f, 1.0f});

    vk::RenderingAttachmentInfo colorAttachmentInfo{
        .imageView = *swapChainImageViews[imageIndex],
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = clearValue};

    // rendering area description
    vk::RenderingInfo renderingInfo{
        .renderArea = vk::Rect2D{.offset{0, 0}, .extent = swapChainExtent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorAttachmentInfo};

    /// begin dynamic rendering
    commandBuffer.beginRendering(renderingInfo);

    // viewport config
    vk::Viewport viewport{.x = 0.0f,
                          .y = 0.0f,
                          .width = static_cast<float>(swapChainExtent.width),
                          .height = static_cast<float>(swapChainExtent.height),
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

    // draw triangle (we process 3 vertices and have one inctance)
    commandBuffer.draw(static_cast<uint32_t>(vertices.size()), 1, 0, 0);

    // finish dynamic rendering
    commandBuffer.endRendering();

    // transition image for presentation
    transitionImageLayout(
        imageIndex, vk::ImageLayout::eColorAttachmentOptimal,
        vk::ImageLayout::ePresentSrcKHR,

        // prev operation wrote color attachment data
        vk::AccessFlagBits2::eColorAttachmentWrite,

        // presentation does not use a Vulkan shader access mask
        {},

        // Wait for color attachment writes.
        vk::PipelineStageFlagBits2::eColorAttachmentOutput,

        // No further Vulkan pipeline stage is required here.
        vk::PipelineStageFlagBits2::eNone);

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

    vk::MemoryRequirements memRequirements =
        buffer.getMemoryRequirements();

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

  /*srcOffset->	Where to begin reading in the source buffer
   * dstOffset->	Where to begin writing in the destination buffer
   * size->	Number of bytes to copy */
  void copyBuffer(vk::raii::Buffer &sourceBuffer, vk::raii::Buffer &dstBuffer,
                  vk::DeviceSize size) {
    // alloc temp command buffer
    vk::CommandBufferAllocateInfo allocInfo{
        .commandPool = *commandPool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1};

    auto allocatedCommandBuffers = device.allocateCommandBuffers(allocInfo);
    vk::raii::CommandBuffer commandCopyBuffer =
        std::move(allocatedCommandBuffers.front());

    // begin recording
    commandCopyBuffer.begin(
        {.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});

    // record the buffer copy
    commandCopyBuffer.copyBuffer(*sourceBuffer, *dstBuffer,
                                 vk::BufferCopy{0, 0, size});

    // finish recording
    commandCopyBuffer.end();

    //Submit the copy command to the graphics queue
    graphicsQueue.submit(vk::SubmitInfo{.commandBufferCount = 1,
                                        .pCommandBuffers = &*commandCopyBuffer},
                         nullptr);

    // Wait until the copy has completed
    graphicsQueue.waitIdle();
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
