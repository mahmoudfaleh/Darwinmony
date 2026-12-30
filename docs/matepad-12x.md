# MatePad 12 X GPU investigation

This branch starts from Droidmony d6d990b. It retains the upstream Android application and graphics drivers. There is no verified MatePad 12 X GPU backend yet.

Huawei lists [Kirin T90A](https://consumer.huawei.com/uk/tablets/matepad-12-x/specs/) and [Kirin T92B](https://consumer.huawei.com/nl/tablets/matepad-12-x-2025/specs/) for different editions. The [upstream Kirin 990 path](kirin990.md) targets Mali-G76 and a specific Job Manager kernel ABI. A Kirin brand name alone does not establish compatibility.

Run `sh tools/matepad-gpu.sh` from a host with one authorized ADB device. The script reads model, kernel, GLES renderer, graphics device node names and Vulkan library names. It does not install anything or choose a driver. Use `sh tests/matepad.sh` to exercise the classifier with offline samples.

Before enabling any driver, verify the renderer, device ABI, system version, native buffer sharing and fence behavior on the target tablet. Reuse the upstream compositor, runtime, input and firmware code. Keep vendor-specific changes in the GPU backend. Run the existing display and blur tests on the target before claiming hardware support.
