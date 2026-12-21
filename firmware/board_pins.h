#pragma once

// Wiring confirmed from the supplied basic and voice assistant diagrams.
namespace campus_board {
constexpr int kOledSda = 0;
constexpr int kOledScl = 1;
constexpr int kLampTx = 2;
constexpr int kRightInfrared = 3;
constexpr int kLeftInfrared = 4;
constexpr int kPanServo = 5;
constexpr int kTiltServo = 6;
constexpr int kI2sBclk = 7;
constexpr int kI2sLrc = 10;
constexpr int kMicData = 20;
constexpr int kSpeakerData = 21;
}
