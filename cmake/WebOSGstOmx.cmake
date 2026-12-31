set(omx_version "1.0.0")
set(omx_url "https://github.com/Levvine/webos-gst-omx-fix/releases/download/v${omx_version}")
set(omx_root "${CMAKE_CURRENT_BINARY_DIR}/webos-gst-omx-fix-${omx_version}")
set(omx_source "${omx_root}-source.tar.gz")

file(DOWNLOAD "${omx_url}/webos-gst-omx-fix-${omx_version}-source.tar.gz" "${omx_source}"
        EXPECTED_HASH SHA256=5fbd61696ce37772d43a5f978a3b7ca74f71c958fa2c9d334854481149d0666d)
file(ARCHIVE_EXTRACT INPUT "${omx_source}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
file(DOWNLOAD "${omx_url}/libgstomx.so" "${omx_root}/dist/libgstomx.so"
        EXPECTED_HASH SHA256=ee7caf7c6f4f641cd10295a384d11e0cfc24b72ebf95b2f51412de23672b374c)

include("${omx_root}/WebOSGstOmxFix.cmake")
webos_gst_omx_fix(moonlight)
install(FILES "${omx_root}/LICENSE" "${omx_root}/THIRD_PARTY_NOTICES" "${omx_source}" DESTINATION omx-fix)
