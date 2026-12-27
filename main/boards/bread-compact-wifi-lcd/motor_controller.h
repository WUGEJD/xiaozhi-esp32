#ifndef MOTOR_CONTROLLER_H
#define MOTOR_CONTROLLER_H

#include <cstdint>
#include <string>
#include <driver/gpio.h>
#include <esp_timer.h>
#include "mcp_server.h"

class MotorController {
public:
    MotorController(gpio_num_t in1_1, gpio_num_t in2_1,
                    gpio_num_t in1_2, gpio_num_t in2_2)
        : pins_{{in1_1, in2_1}, {in1_2, in2_2}} {
        for (int i = 0; i < 2; ++i) {
            gpio_config_t io_conf = {};
            io_conf.intr_type = GPIO_INTR_DISABLE;
            io_conf.mode = GPIO_MODE_OUTPUT;
            io_conf.pin_bit_mask =
                (1ULL << pins_[i].first) | (1ULL << pins_[i].second);
            io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
            io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
            gpio_config(&io_conf);
            Stop(i);
        }

        timer_args_.callback = &TimerCallback;
        timer_args_.arg = this;
        timer_args_.dispatch_method = ESP_TIMER_TASK;
        timer_args_.name = "motor_safety_timer";
        timer_args_.skip_unhandled_events = true;

        esp_timer_create(&timer_args_, &timer_);
        esp_timer_start_periodic(timer_, 100 * 1000);

        RegisterTools();
    }

    ~MotorController() {
        if (timer_ != nullptr) {
            esp_timer_stop(timer_);
            esp_timer_delete(timer_);
        }
        StopAll();
    }

    void SetMotor(int index, int direction, uint32_t duration_ms = 1000) {
        if (index < 0 || index >= 2) {
            return;
        }

        Stop(index);

        if (direction == 1) {
            gpio_set_level(pins_[index].first, 1);
            gpio_set_level(pins_[index].second, 0);
        } else if (direction == 2) {
            gpio_set_level(pins_[index].first, 0);
            gpio_set_level(pins_[index].second, 1);
        }

        if (direction != 0) {
            deadline_[index] =
                esp_timer_get_time() / 1000 + duration_ms;
        } else {
            deadline_[index] = 0;
        }
    }

    void Stop(int index) {
        if (index < 0 || index >= 2) {
            return;
        }

        gpio_set_level(pins_[index].first, 0);
        gpio_set_level(pins_[index].second, 0);
        deadline_[index] = 0;
    }

    void StopAll() {
        for (int i = 0; i < 2; ++i) {
            Stop(i);
        }
    }

    void MoveAll(int direction, uint32_t duration_ms = 1000) {
        for (int i = 0; i < 2; ++i) {
            SetMotor(i, direction, duration_ms);
        }
    }
private:
    struct MotorPins {
        gpio_num_t first;
        gpio_num_t second;
    };

    static void TimerCallback(void* arg) {
        auto* controller = static_cast<MotorController*>(arg);
        int64_t now = esp_timer_get_time() / 1000;

        for (int i = 0; i < 2; ++i) {
            if (controller->deadline_[i] != 0 &&
                now >= controller->deadline_[i]) {
                controller->Stop(i);
            }
        }
    }

    void RegisterTools() {
        auto& mcp_server = McpServer::GetInstance();

        mcp_server.AddTool(
            "self.motor.move",
            "Control one or both motors. "
            "motor: 0 means both, 1 means motor A, 2 means motor B. "
            "direction: 1 forward, 2 reverse, 0 stop. "
            "duration_ms: 100-10000 milliseconds.",
            PropertyList({
                Property("motor", kPropertyTypeInteger, 0, 0, 2),
                Property("direction", kPropertyTypeInteger, 0, 0, 2),
                Property("duration_ms", kPropertyTypeInteger, 2000, 100, 10000)
            }),
            [this](const PropertyList& properties) -> ToolResult {
                int motor = properties["motor"].value<int>();
                int direction = properties["direction"].value<int>();
                int duration_ms =
                    properties["duration_ms"].value<int>();

                if (direction == 0) {
                    if (motor == 0) {
                        StopAll();
                    } else {
                        Stop(motor - 1);
                    }
                    return true;
                }

                if (motor == 0) {
                    MoveAll(direction,
                            static_cast<uint32_t>(duration_ms));
                } else {
                    SetMotor(motor - 1, direction,
                             static_cast<uint32_t>(duration_ms));
                }

                return true;
            }
        );

        mcp_server.AddTool(
            "self.motor.stop_all",
            "Stop both motors immediately.",
            PropertyList(),
            [this](const PropertyList&) -> ToolResult {
                StopAll();
                return true;
            }
        );
    }

    MotorPins pins_[2];
    uint64_t deadline_[2] = {};
    esp_timer_handle_t timer_ = nullptr;
    esp_timer_create_args_t timer_args_ = {};
};

#endif // MOTOR_CONTROLLER_H
