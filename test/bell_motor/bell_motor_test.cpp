#include "bell_motor.h"

#include <doctest/doctest.h>
#include <driver/ledc.h>
#include <esp_timer.h>

#include <stdexcept>

namespace netbell {

IoExpander::IoExpander() { fake::motor_enabled = false; }

void IoExpander::set(Pin pin, bool high) {
    CHECK(pin == Pin::MotorEnable);
    CHECK(fake::duty == 0);
    fake::motor_enabled = high;
}

namespace {

struct Bell {
    Bell() {
        fake::now_us = 0;
        fake::fail_duty = false;
        fake::timers_armed = false;
    }

    IoExpander expander;
    BellMotor motor{expander};
    esp_timer &burst = fake::timers.at("bell_burst");
    esp_timer &cutoff = fake::timers.at("bell_cutoff");
};

TEST_CASE_FIXTURE(Bell, "GPIO2 starts off and both timers are armed before full power") {
    CHECK(fake::pwm_channel.gpio_num == 2);
    CHECK(fake::pwm_timer.freq_hz == 500);
    CHECK(fake::pwm_timer.duty_resolution == LEDC_TIMER_10_BIT);
    CHECK(fake::duty == 0);
    CHECK_FALSE(fake::motor_enabled);
    motor.start(20);
    CHECK(fake::motor_enabled);
    CHECK(fake::timers_armed);
    CHECK(fake::duty == 1024);
    fake::now_us = 10'000;
    burst.fire();
    CHECK(fake::duty == 204);
    fake::now_us = 30'000'000;
    cutoff.fire();
    CHECK(fake::duty == 0);
    burst.fire();
    CHECK(fake::duty == 0);
}

TEST_CASE_FIXTURE(Bell, "old callbacks cannot shorten the next burst or restart a stopped motor") {
    motor.start(20);
    fake::now_us = 29'999'999;
    motor.stop();
    CHECK_FALSE(fake::motor_enabled);
    CHECK(burst.delay == 0);
    CHECK(cutoff.delay == 0);
    motor.start(0);
    CHECK(fake::motor_enabled);
    ++fake::now_us;
    burst.fire();
    cutoff.fire();
    CHECK(fake::duty == 1024);
    fake::now_us += 10'000;
    burst.fire();
    CHECK(fake::duty == 153);
    motor.stop();
    burst.fire();
    CHECK(fake::duty == 0);
    motor.start(100);
    fake::now_us += 10'000;
    burst.fire();
    CHECK(fake::duty == 409);
    motor.stop();
    CHECK(fake::duty == 0);
    CHECK_FALSE(fake::motor_enabled);
}

TEST_CASE_FIXTURE(Bell, "either timer failing prevents power to the motor") {
    SUBCASE("burst") { burst.fail_start = true; }
    SUBCASE("cutoff") { cutoff.fail_start = true; }
    CHECK_THROWS_AS(motor.start(20), std::runtime_error);
    CHECK(fake::duty == 0);
}

TEST_CASE_FIXTURE(Bell, "an unsuccessful stop triggers the driver's error check") {
    motor.start(20);
    fake::fail_duty = true;
    CHECK_THROWS_AS(motor.stop(), std::runtime_error);
}

}  // namespace
}  // namespace netbell
