
// TO use C++ 20 designated initializers for vulkan structures, must be defined
// before including the vulkan-hpp headers
#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS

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
#include <iostream>
#include <stdexcept>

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

  // the debug messenger must be destroyed before its instance, and the instance
  // must be destroyed before the context
  vk::raii::Context context; // entry point for vulkan raii system
  vk::raii::Instance instance =
      nullptr; // declares a raii wrapper for a vulkan instance
  vk::raii::DebugUtilsMessengerEXT debugMessenger = nullptr;
  vk::raii::PhysicalDevice physicalDevice =
      nullptr; // selected actual GPU e.g discrete, integrated
  vk::raii::Device device =
      nullptr; // logical device to interface with our selected physical device
  vk::raii::Queue graphicsQueue =
      nullptr; // a queue is where we submit gpu work( capabilities classes:
               // graphics(rendering ops), compute(general purpose GPU
               // computation), transfer(memory transfer ops))

  // index of queue family we wanna use for graphics operation
  uint32_t graphicsQueueFamilyIndex = 0;

  /*
   * order maintained, objects destroyed in reverse declaration order
   */
  GLFWGuard glfwGuard;
  GLFWwindow *window = nullptr;

  void initWindow() {
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);

    window =
        glfwCreateWindow(width, height, "Vulkan Learning", nullptr, nullptr);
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

    pickPhysicalDevice();
    createLogicalDevice();
    retrieveGraphicsQueue();
  }

  void mainLoop() {
    while (!glfwWindowShouldClose(window)) {
      glfwPollEvents();
    }
  }

  void cleanup() {
    if (window != nullptr) {
      glfwDestroyWindow(window);
      window = nullptr;
    }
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
    vk::ApplicationInfo appInfo{.pApplicationName = "Vulkab Learning",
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
  int32_t findGraphicsQueueFamily(const vk::raii::PhysicalDevice &gpu) {
    auto queueFamilies = gpu.getQueueFamilyProperties();

    for (uint32_t i{0}; i < queueFamilies.size(); ++i) {
      const auto &queueFamily = queueFamilies[i];

      bool supportsGraphics = static_cast<bool>(queueFamily.queueFlags &
                                                vk::QueueFlagBits::eGraphics);

      // check if queue family contains at least one queue
      bool hasQueues = queueFamily.queueCount > 0;

      if (supportsGraphics && hasQueues) {
        return static_cast<int32_t>(i);
      }
    }

    return -1;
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
    int32_t graphicsIndex = findGraphicsQueueFamily(gpu);

    if (graphicsIndex < 0) {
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

        graphicsQueueFamilyIndex =
            static_cast<uint32_t>(findGraphicsQueueFamily(physicalDevice));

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

    vk::DeviceQueueCreateInfo queueCreateInfo{
        .queueFamilyIndex = graphicsQueueFamilyIndex,
        .queueCount = 1,
        .pQueuePriorities = &queuePriority};

    vk::StructureChain<vk::PhysicalDeviceFeatures2,
                       vk::PhysicalDeviceVulkan11Features,
                       vk::PhysicalDeviceVulkan13Features,
                       vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>
        feature_chain;

    feature_chain.get<vk::PhysicalDeviceVulkan11Features>()
        .shaderDrawParameters = true;

    feature_chain.get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering =
        true;

    feature_chain.get<vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>()
        .extendedDynamicState = true;

    const std::vector<const char *> deviceExtensions = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    vk::DeviceCreateInfo deviceCreateInfo{
        .pNext = &feature_chain.get<vk::PhysicalDeviceFeatures2>(),
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queueCreateInfo,
        .enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size()),
        .ppEnabledExtensionNames = deviceExtensions.data()};

    device = vk::raii::Device(physicalDevice, deviceCreateInfo);
  }

  // retrieve the graphics queue we requested
  void retrieveGraphicsQueue() {
    graphicsQueue = vk::raii::Queue(device, graphicsQueueFamilyIndex, 0);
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
