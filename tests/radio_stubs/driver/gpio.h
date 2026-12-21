#pragma once
using gpio_num_t = int;
constexpr int GPIO_NUM_NC = -1;
constexpr int GPIO_MODE_OUTPUT = 1;
inline void gpio_reset_pin(int) {}
inline void gpio_set_direction(int, int) {}
inline void gpio_set_level(int, int) {}
