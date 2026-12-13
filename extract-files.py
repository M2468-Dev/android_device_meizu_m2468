#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

from extract_utils.file import File
from extract_utils.fixups_blob import (
    BlobFixupCtx,
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixups,
    lib_fixups_user_type,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)

namespace_imports = [
    'device/meizu/m2468',
    'hardware/qcom-caf/wlan',
    'hardware/qcom-caf/sm8550',
    'vendor/qcom/opensource/commonsys-intf/display',
    'vendor/qcom/opensource/dataservices',
]

def lib_fixup_vendor_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}-{partition}' if partition == 'vendor' else None


lib_fixups: lib_fixups_user_type = {
    **lib_fixups,
    (

    ): lib_fixup_vendor_suffix,
}

blob_fixups: blob_fixups_user_type = {

    'system_ext/lib64/vendor.qti.hardware.qccsyshal@1.2-halimpl.so' : blob_fixup()
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-21.7.so'),

    'vendor/bin/thermal-engine-v2': blob_fixup()
        # generic_dev_add: initialize the cooling ID to -1 so unmapped
        # devices skip the reset of cdev0 and DCVS looks up its type.
        # Reuse two null checks on stores into the calloc'd object.
        .sig_replace('48 00 00 b4 68 3e 00 f9 88 0e 40 f9 48 00 00 b4 68 4a 00 f9',
                     '09 00 80 12 68 3e 00 f9 88 0e 40 f9 69 56 00 b9')
        # reset_dcvs_cooling_device: after a successful lookup, invalidate
        # the last level before requesting 0. A restarted service inherits
        # the kernel state but starts with a zeroed cache. Reuse the unused
        # max_state path formatting block (0x25fb0) and resume at 0x25ff0.
        .sig_replace('03 ff ff d0 63 c0 08 91 e0 83 0b 91 01 20 80 52 02 20 80 52 e4 03 13 2a ec d1 ff 97',
                     'a8 12 00 d0 09 00 80 12 09 0d 0f b9 0d 00 00 14')
        # dcvs_request: return through the error/unlock path on lookup
        # failure instead of trying to open an empty path.
        .sig_replace('6a 00 00 14 9f 06 00 31 00 01 00 54 23 ff ff d0',
                     '6a 00 00 14 9f 06 00 31 e0 0c 00 54'),

    'vendor/lib64/anc.hal.so': blob_fixup()
        .add_needed('libion.so'),

    'vendor/lib64/libqcodec2_core.so': blob_fixup()
        .add_needed('libcodec2_shim.so'),

    'vendor/lib64/vendor.libdpmframework.so': blob_fixup()
        .add_needed('libhidlbase_shim.so'),

    'vendor/lib64/hw/camera.qcom.so': blob_fixup()
        .add_needed('libcamera_session_parameters.meizu.so'),

    'vendor/lib64/libarcsoft_beautyshot.so': blob_fixup()
        .clear_symbol_version('AHardwareBuffer_allocate')
        .clear_symbol_version('AHardwareBuffer_describe')
        .clear_symbol_version('AHardwareBuffer_lock')
        .clear_symbol_version('AHardwareBuffer_release')
        .clear_symbol_version('AHardwareBuffer_unlock'),

    'vendor/lib64/libarcsoft_high_dynamic_range_v5.so': blob_fixup()
        .clear_symbol_version('rpcmem_alloc')
        .clear_symbol_version('rpcmem_free')
        .clear_symbol_version('rpcmem_to_fd'),

    (
        'vendor/bin/hw/android.hardware.security.keymint-service-qti',
        'vendor/bin/hw/android.hardware.security.keymint-service-spu-qti',
        'vendor/lib64/libqtikeymint.so',
        'vendor/lib64/libspukeymint.so',
    ): blob_fixup()
        .add_needed('android.hardware.security.rkp-V3-ndk.so'),

    (
        'vendor/lib64/tms-utils.so',
        'vendor/lib64/nfc_nci.thn31nfc.tms.so',
    ): blob_fixup()
        .add_needed('libbase_shim.so'),

    (
        'vendor/lib64/libdpps.so',
        'vendor/lib64/libsnapdragoncolor-manager.so',
        'vendor/lib64/libsynclight.so',
    ): blob_fixup()
        .replace_needed('libtinyxml2.so', 'libtinyxml2-v34.so'),

    (
        'vendor/bin/poweropt-service',
        'vendor/lib64/libapengine.so',
        'vendor/lib64/libgamepoweroptfeature.so',
        'vendor/lib64/liblearningmodule.so',
        'vendor/lib64/libpowercallback.so',
        'vendor/lib64/libpowercore.so',
    ): blob_fixup()
        .replace_needed('libtinyxml2.so','libtinyxml2-v34.so'),

    (
        'vendor/bin/hw/vendor.qti.media.c2@1.0-service',
        'vendor/bin/hw/vendor.qti.media.c2audio@1.0-service'
    ): blob_fixup()
        .sig_replace('00 21 80 52', '00 24 80 52'),
}

module = ExtractUtilsModule(
    'm2468',
    'meizu',
    blob_fixups=blob_fixups,
    lib_fixups=lib_fixups,
    namespace_imports=namespace_imports,
    add_firmware_proprietary_file=True,
)

if __name__ == '__main__':
    utils = ExtractUtils.device(module)
    utils.run()