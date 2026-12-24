#pragma once

inline constexpr int kTestInterface = 0x54455354;  // 'TEST'

struct TestInterface {
    int (*init_calls)();
    int (*start_calls)();
    int* stop_calls;  // set by the test, so it outlives the plugin
};
