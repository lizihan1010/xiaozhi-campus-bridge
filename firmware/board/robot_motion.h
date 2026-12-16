#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace cardboard {
enum class Mode { Rest, Ready, Listen, Speak, Other };
enum class Gesture { None, Nod, Shake, Left, Right, Center, Wink, Pet };
enum class Mood { Normal, Happy, Sad, Angry, Wow, Sleep, Love, Wink, Star, Pet, Search, Listen, Think, Speak, Auto };

// Called every 40 ms. Angles are in tenths of a degree relative to neutral.
struct Motion {
    int pan = 0, tilt = 0, gaze = 0;
    int candidate = 0, readings = 0, stable = 0, lost = 0, last_side = 0;
    int target = 0, frame = 0, age = 0, gesture_tick = 0;
    Gesture gesture = Gesture::None;
    Mode previous = Mode::Other;
    Mood chosen = Mood::Auto;
    int hold = 0;
    void show(Mood requested) {
        if (requested != Mood::Auto) {
            chosen = requested;
            hold = requested == Mood::Normal ? 0 : 150;
        } else if (hold) --hold;
    }
    Mood expression(Mood feeling, bool thinking) const {
        if (gesture == Gesture::Pet && gesture_tick <= 30) return Mood::Pet;
        if (gesture == Gesture::Wink) return Mood::Wink;
        if (hold) return chosen;
        if (previous == Mode::Ready || (previous == Mode::Listen && thinking)) return Mood::Think;
        if (previous == Mode::Listen) return Mood::Listen;
        if (previous == Mode::Rest && !stable && last_side && lost > 4) return Mood::Search;
        return feeling;
    }

    static int follow(int current, int desired, int step) {
        int delta = desired - current;
        int ramp = std::min(step, (std::abs(delta) + 2) / 3);
        return current + std::clamp(delta, -ramp, ramp);
    }
    static unsigned duty(int angle) {
        int us = 1500 + std::clamp(angle, -220, 220) * 10 / 9;
        return (us * 8192u + 10000u) / 20000u;
    }
    void tick(Mode mode, int sensors, Gesture requested) {
        frame = (frame + 1) % 60000;
        if (mode != previous) {
            age = 0;
            previous = mode;
        } else if (age < 60000) ++age;
        if (sensors != candidate) { candidate = sensors; readings = 0; }
        if (readings < 3 && ++readings == 3) stable = candidate;
        if (requested != Gesture::None) { gesture = requested; gesture_tick = 0; }
        int x = 0, y = 0;
        if (mode == Mode::Other) {
            gesture = Gesture::None;
            target = last_side = lost = 0;
        } else if (gesture != Gesture::None) {
            int t = gesture_tick++;
            switch (gesture) {
                case Gesture::Nod: y = (t < 7 || (t >= 13 && t < 20)) ? 80 : -22; break;
                case Gesture::Shake: x = t < 9 ? -125 : t < 23 ? 125 : t < 34 ? -85 : 0; break;
                case Gesture::Left: x = -190; break;
                case Gesture::Right: x = 190; break;
                case Gesture::Wink: y = -40; break;
                case Gesture::Pet: y = (t < 8 || (t >= 15 && t < 23)) ? -40 : 0; break;
                default: break;
            }
            if (t >= 43) { gesture = Gesture::None; target = 0; }
        } else if (mode == Mode::Rest) {
            if (stable) {
                lost = 0;
                if (stable != 3) {
                    last_side = stable == 1 ? -1 : 1;
                    target = std::clamp(target + last_side * 30, -220, 220);
                } else last_side = 0;
                y = -25;
            } else {
                if (lost < 1000) ++lost;
                if (lost == 10) target = std::clamp(target + last_side * 45, -220, 220);
                if (lost > 33) { target = 0; last_side = 0; }
            }
            x = target;
        } else {
            target = last_side = lost = 0;
            if (mode == Mode::Ready) y = -55;
            if (mode == Mode::Listen) y = age < 9 ? -45 : -15;
            if (mode == Mode::Speak) {
                int beat = age % 56;
                y = beat < 9 ? 45 : beat < 17 ? -15 : 0;
                x = (age / 56 % 2 ? 1 : -1) * 30;
            }
        }
        pan = follow(pan, x, 30);
        tilt = follow(tilt, y, 16);
        gaze = std::clamp((x + pan) / 35, -10, 10);
    }
};
} // namespace cardboard
