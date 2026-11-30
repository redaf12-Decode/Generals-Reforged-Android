/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/


/*
 * Vulkan physical-device query for the launcher's System Requirements screen.
 *
 * Android's SDK has no Java Vulkan binding, so the only way a launcher can read
 * VkPhysicalDeviceProperties is through the loader itself.  This file is that call, and nothing
 * else: it creates an instance, enumerates the physical devices, reports each one's properties,
 * extensions and the three features the engine requires, and destroys everything before returning.
 * It never creates a logical device, a queue or a swapchain, so it cannot disturb the game's later
 * use of the driver, and it touches no game code.
 *
 * It is a separate library (libgpuinfo.so) rather than part of libgenerals.so on purpose: loading
 * the engine to ask a question would run the engine's static initialisers in the launcher process.
 *
 * The answer is a String[] in a small text protocol, so the parsing stays plain Java and
 * unit-tested on the host:
 *
 *   element 0          the probe's own outcome - "probe=2", "status=...", and on failure the
 *                      VkResult that ended it, so "no Vulkan device" is never confused with
 *                      "the loader could not be asked"
 *   element 1..n       one report per physical device, as "key=value" lines
 *
 * status=devices     the enumeration ran; deviceCount devices follow
 * status=no-device   the enumeration ran and the loader lists no physical device
 * status=create-instance-failed / enumerate-failed / out-of-memory
 *                    the probe could not answer; vkResult/vkResultName say why
 *
 * Only the first two cases describe the device.  The rest mean the question was not answered,
 * which the launcher reports as "could not be verified", never as "no Vulkan".
 */

#include <jni.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define FEATURE_COUNT 3
/* A device list or an extension list can change between the size query and the fetch; the spec
 * answers that with VK_INCOMPLETE, and a bounded retry turns it into an answer instead of a
 * spurious failure. */
#define DEVICE_ENUM_ATTEMPTS 4
#define EXTENSION_ENUM_ATTEMPTS 3

/* One device's report, built as text.  4 KB is far more than the properties and three extensions
 * need; anything a driver overflows is truncated rather than overrunning the buffer. */
typedef struct {
    char *text;
    size_t capacity;
    size_t length;
} Report;

static void report_init(Report *report, char *buffer, size_t capacity) {
    report->text = buffer;
    report->capacity = capacity;
    report->length = 0;
    if (capacity > 0) {
        buffer[0] = '\0';
    }
}

static void report_append(Report *report, const char *format, ...) {
    if (report->text == NULL || report->length + 1 >= report->capacity) {
        return;
    }
    va_list args;
    va_start(args, format);
    int written = vsnprintf(report->text + report->length, report->capacity - report->length,
            format, args);
    va_end(args);
    if (written > 0) {
        report->length += (size_t) written;
        if (report->length >= report->capacity) {
            report->length = report->capacity - 1;
        }
    }
}

/* The symbolic name of a VkResult, for the header's diagnostic line.  Only the codes the probe can
 * actually meet are named; anything else is reported numerically and never guessed. */
static const char *vk_result_name(VkResult result) {
    switch (result) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_NOT_READY: return "VK_NOT_READY";
        case VK_TIMEOUT: return "VK_TIMEOUT";
        case VK_INCOMPLETE: return "VK_INCOMPLETE";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
        case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
        case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
        case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
        case VK_ERROR_UNKNOWN: return "VK_ERROR_UNKNOWN";
        default: return NULL;
    }
}

/* Whether the loader offers an instance-level extension.  Optional by design: a loader without it
 * still enumerates devices, the driver name is just missing. */
static int has_instance_extension(const char *wanted) {
    uint32_t capacity = 16;
    for (int attempt = 0; attempt < EXTENSION_ENUM_ATTEMPTS; attempt++) {
        uint32_t count = capacity;
        VkExtensionProperties *properties = calloc(count, sizeof(VkExtensionProperties));
        if (properties == NULL) {
            return 0;
        }
        VkResult result = vkEnumerateInstanceExtensionProperties(NULL, &count, properties);
        int found = 0;
        if (result == VK_SUCCESS || result == VK_INCOMPLETE) {
            for (uint32_t i = 0; i < count && i < capacity; i++) {
                if (strcmp(properties[i].extensionName, wanted) == 0) {
                    found = 1;
                    break;
                }
            }
        }
        free(properties);
        if (found) {
            return 1;
        }
        if (result != VK_INCOMPLETE) {
            return 0;
        }
        capacity *= 2;
    }
    return 0;
}

/* Whether a physical device reports an extension.  A driver may return VK_INCOMPLETE when its list
 * grew between the size query and the fetch; the entries written are valid, so they are searched
 * and the fetch is retried with a larger array before giving up. */
static int has_device_extension(VkPhysicalDevice device, const char *wanted) {
    uint32_t capacity = 64;
    for (int attempt = 0; attempt < EXTENSION_ENUM_ATTEMPTS; attempt++) {
        uint32_t count = capacity;
        VkExtensionProperties *properties = calloc(count, sizeof(VkExtensionProperties));
        if (properties == NULL) {
            return 0;
        }
        VkResult result = vkEnumerateDeviceExtensionProperties(device, NULL, &count, properties);
        int found = 0;
        if (result == VK_SUCCESS || result == VK_INCOMPLETE) {
            for (uint32_t i = 0; i < count && i < capacity; i++) {
                if (strcmp(properties[i].extensionName, wanted) == 0) {
                    found = 1;
                    break;
                }
            }
        }
        free(properties);
        if (found) {
            return 1;
        }
        if (result != VK_INCOMPLETE) {
            return 0;
        }
        capacity *= 2;
    }
    return 0;
}

/* VK_KHR_driver_properties is optional.  Reached through the loader rather than a link-time symbol,
 * because a 1.0 instance only has the KHR spelling and a 1.1+ instance has both.  A driver that
 * ignores the chain leaves the fields empty, and nothing is reported for them. */
static void append_driver_properties(Report *report, VkInstance instance, VkPhysicalDevice device,
        const VkPhysicalDeviceProperties *properties) {
    PFN_vkGetPhysicalDeviceProperties2 getProperties2 = NULL;
    if (properties->apiVersion >= VK_API_VERSION_1_1) {
        getProperties2 = (PFN_vkGetPhysicalDeviceProperties2) vkGetInstanceProcAddr(
                instance, "vkGetPhysicalDeviceProperties2");
    }
    if (getProperties2 == NULL) {
        getProperties2 = (PFN_vkGetPhysicalDeviceProperties2) vkGetInstanceProcAddr(
                instance, "vkGetPhysicalDeviceProperties2KHR");
    }
    if (getProperties2 == NULL) {
        return;
    }
    VkPhysicalDeviceDriverPropertiesKHR driver;
    memset(&driver, 0, sizeof(driver));
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES_KHR;
    VkPhysicalDeviceProperties2 properties2;
    memset(&properties2, 0, sizeof(properties2));
    properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties2.pNext = &driver;
    getProperties2(device, &properties2);
    if (driver.driverName[0] != '\0') {
        report_append(report, "driverName=%s\n", driver.driverName);
    }
    if (driver.driverInfo[0] != '\0') {
        report_append(report, "driverInfo=%s\n", driver.driverInfo);
    }
}

/* One physical device, as the driver describes it.  The extensions and features listed are the ones
 * AndroidRequirements names - the renderer's own requirements, not this file's opinion - and each is
 * reported present or absent so the Java side can say which one is missing. */
static void append_device(Report *report, VkInstance instance, VkPhysicalDevice device) {
    VkPhysicalDeviceProperties properties;
    memset(&properties, 0, sizeof(properties));
    vkGetPhysicalDeviceProperties(device, &properties);

    report_append(report, "name=%s\n", properties.deviceName);
    report_append(report, "vendor=0x%x\n", properties.vendorID);
    report_append(report, "device=0x%x\n", properties.deviceID);
    report_append(report, "type=%d\n", (int) properties.deviceType);
    report_append(report, "api=%d\n", (int) properties.apiVersion);
    report_append(report, "driver=%d\n", (int) properties.driverVersion);
    append_driver_properties(report, instance, device, &properties);

    static const char *required_extensions[] = {
        "VK_KHR_swapchain",
        "VK_KHR_maintenance1",
        NULL,
    };
    for (int i = 0; required_extensions[i] != NULL; i++) {
        int present = has_device_extension(device, required_extensions[i]);
        report_append(report, "ext=%s:%d\n", required_extensions[i], present ? 1 : 0);
    }

    VkPhysicalDeviceFeatures features;
    memset(&features, 0, sizeof(features));
    vkGetPhysicalDeviceFeatures(device, &features);
    static const char *feature_names[FEATURE_COUNT] = {
        "independentBlend", "imageCubeArray", "sampleRateShading",
    };
    const VkBool32 feature_values[FEATURE_COUNT] = {
        features.independentBlend,
        features.imageCubeArray,
        features.sampleRateShading,
    };
    for (int i = 0; i < FEATURE_COUNT; i++) {
        report_append(report, "feature=%s:%d\n", feature_names[i],
                feature_values[i] != VK_FALSE ? 1 : 0);
    }
}

/* Enumerates the physical devices, retrying when the count changes under it (VK_INCOMPLETE).
 * On success *devices_out is either NULL (zero devices) or an array the caller must free. */
static VkResult enumerate_physical_devices(VkInstance instance, uint32_t *count_out,
        VkPhysicalDevice **devices_out) {
    *count_out = 0;
    *devices_out = NULL;
    for (int attempt = 0; attempt < DEVICE_ENUM_ATTEMPTS; attempt++) {
        uint32_t count = 0;
        VkResult result = vkEnumeratePhysicalDevices(instance, &count, NULL);
        if (result != VK_SUCCESS) {
            return result;
        }
        if (count == 0) {
            return VK_SUCCESS;
        }
        VkPhysicalDevice *devices = calloc(count, sizeof(VkPhysicalDevice));
        if (devices == NULL) {
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        result = vkEnumeratePhysicalDevices(instance, &count, devices);
        if (result == VK_SUCCESS) {
            *count_out = count;
            *devices_out = devices;
            return VK_SUCCESS;
        }
        free(devices);
        if (result != VK_INCOMPLETE) {
            return result;
        }
    }
    return VK_INCOMPLETE;
}

/* The array the Java side reads: element 0 is the header, then one element per device. */
static jobjectArray build_result(JNIEnv *env, const char *header, VkInstance instance,
        uint32_t count, VkPhysicalDevice *devices) {
    jclass stringClass = (*env)->FindClass(env, "java/lang/String");
    if (stringClass == NULL) {
        return NULL;
    }
    jsize length = (jsize) count + 1;
    jobjectArray result = (*env)->NewObjectArray(env, length, stringClass, NULL);
    if (result == NULL) {
        return NULL;
    }
    jstring headerText = (*env)->NewStringUTF(env, header);
    if (headerText == NULL) {
        return NULL;
    }
    (*env)->SetObjectArrayElement(env, result, 0, headerText);
    (*env)->DeleteLocalRef(env, headerText);
    if ((*env)->ExceptionCheck(env)) {
        return NULL;
    }

    char buffer[4096];
    for (uint32_t i = 0; i < count; i++) {
        Report report;
        report_init(&report, buffer, sizeof(buffer));
        append_device(&report, instance, devices[i]);
        jstring text = (*env)->NewStringUTF(env, buffer);
        if (text == NULL) {
            return NULL;
        }
        (*env)->SetObjectArrayElement(env, result, (jsize) (i + 1), text);
        (*env)->DeleteLocalRef(env, text);
        if ((*env)->ExceptionCheck(env)) {
            return NULL;
        }
    }
    return result;
}

/* A header-only answer, for the paths that could not reach a device list. */
static jobjectArray build_failure(JNIEnv *env, const char *status, VkResult result,
        uint32_t instanceApi) {
    char header[256];
    Report report;
    report_init(&report, header, sizeof(header));
    report_append(&report, "probe=2\nstatus=%s\n", status);
    report_append(&report, "vkResult=%d\n", (int) result);
    const char *name = vk_result_name(result);
    if (name != NULL) {
        report_append(&report, "vkResultName=%s\n", name);
    }
    report_append(&report, "deviceCount=0\ninstanceApi=%d\n", (int) instanceApi);
    return build_result(env, header, VK_NULL_HANDLE, 0, NULL);
}

JNIEXPORT jobjectArray JNICALL
Java_com_ports_zerohourreforged_NativeVulkanProbe_nativeEnumerate(JNIEnv *env, jclass clazz) {
    (void) clazz;

    /* Ask the loader for no more than it has: a 1.1 instance is what exposes the driver's own name,
     * but asking a 1.0 loader for one fails with VK_ERROR_INCOMPATIBLE_DRIVER, which would look like
     * a driver fault instead of a loader limit. */
    uint32_t instanceApi = VK_API_VERSION_1_0;
    PFN_vkEnumerateInstanceVersion enumerateVersion =
            (PFN_vkEnumerateInstanceVersion) vkGetInstanceProcAddr(VK_NULL_HANDLE,
                    "vkEnumerateInstanceVersion");
    uint32_t loaderApi = 0;
    if (enumerateVersion != NULL && enumerateVersion(&loaderApi) == VK_SUCCESS) {
        if (loaderApi < VK_API_VERSION_1_0) {
            instanceApi = loaderApi;
        } else if (loaderApi > VK_API_VERSION_1_1) {
            instanceApi = VK_API_VERSION_1_1;
        } else {
            instanceApi = loaderApi;
        }
    }

    /* On a 1.0 instance the driver name needs VK_KHR_get_physical_device_properties2; it is enabled
     * only when the loader lists it, and its absence costs the name, not the device list. */
    const char *enabledExtension = NULL;
    if (instanceApi < VK_API_VERSION_1_1
            && has_instance_extension("VK_KHR_get_physical_device_properties2")) {
        enabledExtension = "VK_KHR_get_physical_device_properties2";
    }

    VkApplicationInfo application;
    memset(&application, 0, sizeof(application));
    application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    application.pApplicationName = "ZeroHourReforged";
    application.applicationVersion = 1;
    application.pEngineName = "ZeroHourReforged";
    application.engineVersion = 1;
    application.apiVersion = instanceApi;

    VkInstanceCreateInfo createInfo;
    memset(&createInfo, 0, sizeof(createInfo));
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &application;
    if (enabledExtension != NULL) {
        createInfo.enabledExtensionCount = 1;
        createInfo.ppEnabledExtensionNames = &enabledExtension;
    }

    VkInstance instance = VK_NULL_HANDLE;
    VkResult result = vkCreateInstance(&createInfo, NULL, &instance);
    if (result != VK_SUCCESS || instance == VK_NULL_HANDLE) {
        if (result == VK_SUCCESS) {
            result = VK_ERROR_INITIALIZATION_FAILED;
        }
        return build_failure(env, "create-instance-failed", result, instanceApi);
    }

    uint32_t count = 0;
    VkPhysicalDevice *devices = NULL;
    result = enumerate_physical_devices(instance, &count, &devices);
    if (result != VK_SUCCESS) {
        vkDestroyInstance(instance, NULL);
        return build_failure(env,
                result == VK_ERROR_OUT_OF_HOST_MEMORY ? "out-of-memory" : "enumerate-failed",
                result, instanceApi);
    }

    char header[256];
    Report report;
    report_init(&report, header, sizeof(header));
    report_append(&report, "probe=2\nstatus=%s\ndeviceCount=%u\ninstanceApi=%d\n",
            count == 0 ? "no-device" : "devices", (unsigned) count, (int) instanceApi);
    if (enabledExtension != NULL) {
        report_append(&report, "instanceExtension=%s\n", enabledExtension);
    }

    jobjectArray answer = build_result(env, header, instance, count, devices);
    free(devices);
    vkDestroyInstance(instance, NULL);
    return answer;
}
