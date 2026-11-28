// Copyright (c) 2025 Cwits
// Licensed under the MIT License. See LICENSE file in the project root for details.

#pragma once

#include "gestlib/defines.h"
#include "gestlib/Gestures.h"

#include <array>
#include <vector>
#include <deque>
#include <chrono>
#include <optional>

namespace GestLib {

struct ThreeFingerFSMConfig {
    int   tapTimeout       = 300;   // ms
    int   doubleTapTimeout = 300;   // ms, пауза между отпусканием 1-го тапа и касанием 2-го
    int   doubleTapRadius  = 150;   // driver units, между центрами
    int   holdThreshold    = 800;   // ms, 0 = Hold выключен
    int   decideDistance   = 20;    // driver units: движение меньше - жест не классифицируем
    float swipeRatio       = 1.5f;  // Swipe, если смещение центра > swipeRatio * |изменение разброса пальцев|
    int   moveStep         = 2;     // driver units
    bool  swipeEnabled     = true;
    bool  doubleTapEnabled = true;  // false -> ThreeFingerTap уходит сразу
};

struct GestureRecognizer;
class ThreeFingerFSM {
public:
    ThreeFingerFSM(GestureRecognizer &rec, ThreeFingerFSMConfig cfg);

    bool init(int driverWidth, int driverHeight);
    void outputResolution(int w, int h);

    void begin(const std::array<std::pair<TouchEvent, TouchEvent>, 3>& t, TimePoint now);
    void onEvent(const TouchEvent& e, TimePoint now);
    void endFrame();                 // после обработки всех событий кадра
    void tick(TimePoint now);
    void reset();

    std::optional<TimePoint> nextDeadline() const;
    bool busy() const { return _state != State::Idle; }

private:
    GestureRecognizer & _recognizer;
    ThreeFingerFSMConfig _cfg;
    int _driverWidth;
    int _driverHeight;

    int _outputWidth;
    int _outputHeight;

    enum class State { 
        Idle, 
        Pressed, 
        Swipe, 
        Hold, 
        Swallow, 
        TapWait, 
        DoubleTapPressed 
    };

    struct P { float x, y; };
    struct Metrics { float travel, dSpread; };

    P centroid(int Finger::*px, int Finger::*py) const;
    float spread(P c, int Finger::*px, int Finger::*py) const;
    Metrics measure() const;
    void tryClassify();
    bool centroidMoved(int step) const;
    void emit(GestureState gs);
    void finish();
    void emitTap();
    void emitDoubleTap();

    State _state = State::Idle;
    Finger _f[3];
    TimePoint _downTime{};
    TimePoint _tapDeadline{};
    int _tapX = 0, _tapY = 0;
};

} // namespace GestLib
