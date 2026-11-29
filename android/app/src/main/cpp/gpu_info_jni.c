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
 * The answer is a String[] with one element per physical device, each a set of "key=value" lines
 * that VulkanDeviceInfo.parse() reads.  Keeping the encoding textual means the parsing is plain Java
 * and unit-tested on the host, and this file stays a straight transcription of the Vulkan calls.
 *
 * Returns null when the loader could not be used at all (vkCreateInstance or enumeration failed);
 * an empty array means "the loader works and reports no device", which is a different statement.
 */

#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <vulkan/vulkan.h>

#define FEATURE_COUNT 3

/* One device's report, built as text.  4 KB is far more than the properties and three extensions
 * need; anything a driver overflows is truncated rather than overrunning the buffer. */
typedef struct {
    char *text;
    size_t capacity;
    size_t length;
} Report;

static void report_append(Report *report, const char *format, ...) {
    if (report->length >= report->capacity) {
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

static int has_extension(VkPhysicalDevice device, const char *wanted) {
    uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(device, NULL, &count, NULL) != VK_SUCCESS || count == 0) {
        return 0;
    }
    VkExtensionProperties *properties = calloc(count, sizeof(VkExtensionProperties));
    if (properties == NULL) {
        return 0;
    }
    int found = 0;
    if (vkEnumerateDeviceExtensionProperties(device, NULL, &count, properties) == VK_SUCCESS) {
        for (uint32_t i = 0; i < count; i++) {
            if (strcmp(properties[i].extensionName, wanted) == 0) {
                found = 1;
                break;
            }
        }
    }
    free(properties);
    return found;
}

/* VK_KHR_driver_properties is optional: asked for through the KHR entry point, which every loader
 * that knows the extension provides, and skipped silently when it is absent. */
static void append_driver_properties(Report *report, VkInstance instance, VkPhysicalDevice device,
        const VkPhysicalDeviceProperties *properties) {
    PFN_vkGetPhysicalDeviceProperties2KHR getProperties2 =
            (PFN_vkGetPhysicalDeviceProperties2KHR) vkGetInstanceProcAddr(
                    instance, "vkGetPhysicalDeviceProperties2KHR");
    if (getProperties2 == NULL) {
        return;
    }
    VkPhysicalDeviceDriverPropertiesKHR driver;
    memset(&driver, 0, sizeof(driver));
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES_KHR;
    VkPhysicalDeviceProperties2KHR properties2;
    memset(&properties2, 0, sizeof(properties2));
    properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2_KHR;
    properties2.pNext = &driver;
    getProperties2(device, &properties2);
    /* A driver that ignored the chain leaves driverName empty; do not report a blank line. */
    if (driver.driverName[0] != '\0') {
        report_append(report, "driverName=%s\n", driver.driverName);
    }
    if (driver.driverInfo[0] != '\0') {
        report_append(report, "driverInfo=%s\n", driver.driverInfo);
    }
    (void) properties;
}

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

    /* The extensions the engine needs, each reported present or absent by name.  Only these three
     * are queried: the screen shows a decision, not a driver's whole extension list. */
    static const char *required[] = {
        "VK_KHR_swapchain",
        "VK_KHR_maintenance1",
        NULL,
    };
    for (int i = 0; required[i] != NULL; i++) {
        if (has_extension(device, required[i])) {
            report_append(report, "ext=%s\n", required[i]);
        }
    }

    VkPhysicalDeviceFeatures features;
    memset(&features, 0, sizeof(features));
    vkGetPhysicalDeviceFeatures(device, &features);
    const char *names[FEATURE_COUNT] = {"independentBlend", "imageCubeArray", "sampleRateShading"};
    VkBool32 values[FEATURE_COUNT] = {
        features.independentBlend,
        features.imageCubeArray,
        features.sampleRateShading,
    };
    for (int i = 0; i < FEATURE_COUNT; i++) {
        report_append(report, "feature=%s:%d\n", names[i], values[i] ? 1 : 0);
    }
}

JNIEXPORT jobjectArray JNICALL
Java_com_ports_zerohourreforged_NativeVulkanProbe_nativeEnumerate(JNIEnv *env, jclass clazz) {
    (void) clazz;
    VkApplicationInfo application;
    memset(&application, 0, sizeof(application));
    application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    application.pApplicationName = "ZeroHourReforged";
    application.applicationVersion = 1;
    application.pEngineName = "ZeroHourReforged";
    application.engineVersion = 1;
    /* 1.0 is the floor the engine needs; a 1.1+ driver still enumerates its 1.1+ devices. */
    application.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo createInfo;
    memset(&createInfo, 0, sizeof(createInfo));
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &application;

    VkInstance instance = VK_NULL_HANDLE;
    if (vkCreateInstance(&createInfo, NULL, &instance) != VK_SUCCESS) {
        return NULL;
    }

    jobjectArray result = NULL;
    uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance, &count, NULL) == VK_SUCCESS) {
        VkPhysicalDevice *devices = count == 0 ? NULL : calloc(count, sizeof(VkPhysicalDevice));
        if (count == 0 || devices != NULL) {
            if (count == 0
                    || vkEnumeratePhysicalDevices(instance, &count, devices) == VK_SUCCESS) {
                jclass stringClass = (*env)->FindClass(env, "java/lang/String");
                result = (*env)->NewObjectArray(env, (jsize) count, stringClass, NULL);
                for (uint32_t i = 0; result != NULL && i < count; i++) {
                    char buffer[4096];
                    Report report = {buffer, sizeof(buffer), 0};
                    buffer[0] = '\0';
                    append_device(&report, instance, devices[i]);
                    jstring text = (*env)->NewStringUTF(env, buffer);
                    if (text != NULL) {
                        (*env)->SetObjectArrayElement(env, result, (jsize) i, text);
                        (*env)->DeleteLocalRef(env, text);
                    }
                }
            }
            free(devices);
        }
    }
    vkDestroyInstance(instance, NULL);
    return result;
}
