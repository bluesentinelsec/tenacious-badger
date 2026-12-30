#!/usr/bin/env bash
# Mesa's lavapipe, Vulkan on the CPU, for the Vulkan cases on hosted Linux,
# installed on the runner only and never shipped. A build directory given
# also runs the triangle readback, which the rendering jobs require.
set -euo pipefail
sudo apt-get update
sudo apt-get install --yes --no-install-recommends libvulkan1 mesa-vulkan-drivers
if [[ $# -gt 0 ]]; then
    set +e
    "$1/bin/tb_tests" --verbose rhi_draw.a_triangle_covers_the_target_on_vulkan
    status=$?
    set -e
    if [[ $status -eq 77 ]]; then
        echo "Linux rendering CI requires a Vulkan 1.3 device" >&2
        exit 1
    fi
    exit $status
fi
