//
// SPDX-FileCopyrightText: The LineageOS Project
// SPDX-License-Identifier: Apache-2.0
//

#include <android/log.h>
#include <hardware/camera3.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <new>

// camera.qcom.so loads this library as a dependency and exports its HAL module.
extern "C" camera_module_t HAL_MODULE_INFO_SYM __attribute__((weak, visibility("default")));

namespace {

constexpr char kLogTag[] = "MeizuCameraSession";
constexpr char kFrontId[] = "1";
// Flyme CHI classifies any nonempty, unlisted client as third party.
constexpr char kThirdPartyClient[] = "third_party";

hw_module_methods_t* stockMethods;
camera3_device_ops_t* stockFrontOps;

uint32_t findPackageTag() {
    // CamX registers this pointer with libcamera_metadata for subsequent tag lookups.
    static vendor_tag_ops_t ops{};
    HAL_MODULE_INFO_SYM.get_vendor_tag_ops(&ops);
    const int count = ops.get_tag_count ? ops.get_tag_count(&ops) : 0;
    if (count <= 0 || !ops.get_all_tags || !ops.get_section_name || !ops.get_tag_name ||
        !ops.get_tag_type) {
        return 0;
    }
    std::unique_ptr<uint32_t[]> tags(new (std::nothrow) uint32_t[count]);
    if (!tags) return 0;
    ops.get_all_tags(&ops, tags.get());
    for (int i = 0; i < count; ++i) {
        const uint32_t tag = tags[i];
        const char* section = ops.get_section_name(&ops, tag);
        if (!section || std::strcmp(section, "com.meizu.device") != 0) continue;
        const char* name = ops.get_tag_name(&ops, tag);
        if (name && std::strcmp(name, "package_name") == 0 &&
            ops.get_tag_type(&ops, tag) == TYPE_BYTE) {
            return tag;
        }
    }
    __android_log_print(ANDROID_LOG_WARN, kLogTag, "Missing com.meizu.device.package_name");
    return 0;
}

camera_metadata_t* withThirdPartyClient(const camera_metadata_t* params, uint32_t tag) {
    camera_metadata_ro_entry_t entry{};
    const int lookup = params ? find_camera_metadata_ro_entry(params, tag, &entry) : -ENOENT;
    if (lookup == 0 && (entry.type != TYPE_BYTE || (entry.count && entry.data.u8[0]))) {
        return nullptr;
    }
    if (lookup != 0 && lookup != -ENOENT) return nullptr;

    const size_t entries = params ? get_camera_metadata_entry_count(params) : 0;
    const size_t bytes = params ? get_camera_metadata_data_count(params) : 0;
    const size_t extra =
            calculate_camera_metadata_entry_data_size(TYPE_BYTE, sizeof(kThirdPartyClient));
    camera_metadata_t* copy = allocate_camera_metadata(entries + 1, bytes + extra);
    if (copy && (!params || append_camera_metadata(copy, params) == 0)) {
        const int result = lookup == -ENOENT
                ? add_camera_metadata_entry(copy, tag, kThirdPartyClient, sizeof(kThirdPartyClient))
                : update_camera_metadata_entry(copy, entry.index, kThirdPartyClient,
                                               sizeof(kThirdPartyClient), nullptr);
        if (result == 0) return copy;
    }
    free_camera_metadata(copy);
    __android_log_print(ANDROID_LOG_WARN, kLogTag, "Could not add front camera client to session");
    return nullptr;
}

int configureFrontStreams(const camera3_device_t* device, camera3_stream_configuration_t* config) {
    static const uint32_t packageTag = findPackageTag();
    if (!config || !packageTag ||
        config->operation_mode != CAMERA3_STREAM_CONFIGURATION_NORMAL_MODE) {
        return stockFrontOps->configure_streams(device, config);
    }

    const camera_metadata_t* original = config->session_parameters;
    std::unique_ptr<camera_metadata_t, decltype(&free_camera_metadata)> params(
            withThirdPartyClient(original, packageTag), free_camera_metadata);
    if (!params) return stockFrontOps->configure_streams(device, config);
    // CamX extends the stream configuration beyond the public HAL3 structure.
    // Pass the original object through, including its private fields and HAL outputs.
    config->session_parameters = params.get();
    const int result = stockFrontOps->configure_streams(device, config);
    config->session_parameters = original;
    return result;
}

int openCamera(const hw_module_t* module, const char* id, hw_device_t** out) {
    const int result = stockMethods->open(module, id, out);
    if (result != 0 || !id || std::strcmp(id, kFrontId) != 0 || !out || !*out ||
        (*out)->version < CAMERA_DEVICE_API_VERSION_3_5) {
        return result;
    }

    auto* device = reinterpret_cast<camera3_device_t*>(*out);
    // M2468 CamX returns the same device ops table on every open.
    static camera3_device_ops_t frontOps = [device] {
        stockFrontOps = device->ops;
        auto ops = *stockFrontOps;
        ops.configure_streams = configureFrontStreams;
        return ops;
    }();
    if (device->ops == stockFrontOps) device->ops = &frontOps;
    return result;
}

__attribute__((constructor)) void installCameraShim() {
    auto* module = &HAL_MODULE_INFO_SYM;
    if (!module || module->common.tag != HARDWARE_MODULE_TAG || !module->common.id ||
        std::strcmp(module->common.id, CAMERA_HARDWARE_MODULE_ID) != 0 ||
        !module->common.methods || !module->common.methods->open || !module->get_vendor_tag_ops) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Could not find the CamX camera module");
        return;
    }
    stockMethods = module->common.methods;
    static hw_module_methods_t methods = *stockMethods;
    methods.open = openCamera;
    module->common.methods = &methods;
}

}  // namespace
