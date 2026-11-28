// Copyright (c) 2025 Cwits
// Licensed under the MIT License. See LICENSE file in the project root for details.

#include "gestlib/TwoFingerFSM.h"

#include "gestlib/GestureRecognizer.h"
#include "gestlib/Gestures.h"
#include "gestlib/defines.h"

#include <cmath>
#include <algorithm>
#include <iostream>

namespace GestLib {

ThreeFingerFSM::ThreeFingerFSM(GestureRecognizer &rec, ThreeFingerFSMConfig cfg) :
    _cfg(cfg),
    _recognizer(rec)
{
}

bool ThreeFingerFSM::init(int driverWidth, int driverHeight) {
    _driverWidth = driverWidth;
    _driverHeight = driverHeight;
    return true;
}

void ThreeFingerFSM::outputResolution(int w, int h) {
    
}

std::optional<TimePoint> ThreeFingerFSM::nextDeadline() const {
    if (_state == State::Pressed && _cfg.holdThreshold > 0)
        return _downTime + std::chrono::milliseconds(_cfg.holdThreshold);
    if (_state == State::TapWait) return _tapDeadline;
    return std::nullopt;
}

ThreeFingerFSM::P ThreeFingerFSM::centroid(int Finger::*px, int Finger::*py) const {
    float sx = 0, sy = 0;
    for (const auto& f : _f) { sx += float(f.*px); sy += float(f.*py); }
    return {sx / 3.f, sy / 3.f};
}

float ThreeFingerFSM::spread(P c, int Finger::*px, int Finger::*py) const {
    float s = 0;
    for (const auto& f : _f) s += std::hypot(float(f.*px) - c.x, float(f.*py) - c.y);
    return s / 3.f;
}

void ThreeFingerFSM::begin(const std::array<std::pair<TouchEvent, TouchEvent>, 3>& t, TimePoint now) {
    float cx = 0, cy = 0;
    for (const auto& tr : t) { 
        cx += float(tr.first.x); 
        cy += float(tr.first.y); 
    }
    cx /= 3.f; 
    cy /= 3.f;

    bool secondTap = false;
    if (_state == State::TapWait) {
        secondTap = (now < _tapDeadline) &&
                    (std::hypot(cx - float(_tapX), cy - float(_tapY)) 
                        <= _cfg.doubleTapRadius);
        if (!secondTap) emitTap();
    } else if (_state != State::Idle) {
        reset();
    }

    for (int i = 0; i < 3; ++i) {
        _f[i] = {
            t[i].second.id, 
            t[i].first.x, 
            t[i].first.y, 
            t[i].second.x, 
            t[i].second.y,
            t[i].first.x, t[i].first.y
        };
    }

    _tapX = int(cx); 
    _tapY = int(cy);
    _downTime = now;
    _state = secondTap ? State::DoubleTapPressed : State::Pressed;
}

void ThreeFingerFSM::onEvent(const TouchEvent& e, TimePoint now) {
    Finger* f = nullptr;
    for(auto& c : _f) {
        if(c.id == e.id) 
            f = &c;
    }
    
    if (!f || _state == State::Idle || _state == State::TapWait) return;

    f->x = e.x;
    f->y = e.y;
    if (e.type != TouchEvent::Type::End) return;

    switch (_state) {
        case(State::Pressed): {
            if (now - _downTime <= std::chrono::milliseconds(_cfg.tapTimeout)) {
                if (_cfg.doubleTapEnabled) {
                    _tapDeadline = now + std::chrono::milliseconds(_cfg.doubleTapTimeout);
                    _state = State::TapWait;
                } else {
                    emitTap();
                    _state = State::Idle;
                }
            } else {
                _state = State::Idle;
            }
        } break;
        case(State::DoubleTapPressed): {
            if (now - _downTime <= std::chrono::milliseconds(_cfg.tapTimeout)) 
                emitDoubleTap();
            _state = State::Idle;
        } break;
        case(State::Swipe): 
        case(State::Hold): {
            finish();
        } break;
        default: {
            _state = State::Idle;
        } break;
    }
}

void ThreeFingerFSM::endFrame() {
    switch (_state) {
    case(State::Pressed): { 
        tryClassify();
    } break;
    case(State::Swipe): 
    case(State::Hold): { 
        if (centroidMoved(_cfg.moveStep)) emit(GestureState::Move);
    } break;
    case(State::DoubleTapPressed): {
        const Metrics m = measure();
        if(std::max(m.travel, std::abs(m.dSpread)) >= _cfg.decideDistance) 
            _state = State::Swallow;
    } break;
    default: break;
    }
}

void ThreeFingerFSM::tick(TimePoint now) {
    if (_state == State::Pressed && _cfg.holdThreshold > 0 &&
        now - _downTime >= std::chrono::milliseconds(_cfg.holdThreshold)) 
    {
        _state = State::Hold;
        for (auto& f : _f) { 
            f.rx = f.x; 
            f.ry = f.y; 
        }
        emit(GestureState::Start);
    } else if (_state == State::TapWait && now >= _tapDeadline) {
        emitTap();
        _state = State::Idle;
    }
}

void ThreeFingerFSM::reset() {
    if (_state == State::Swipe || _state == State::Hold) finish();
    _state = State::Idle;
}

ThreeFingerFSM::Metrics ThreeFingerFSM::measure() const {
    const P c0 = centroid(&Finger::sx, &Finger::sy);
    const P c  = centroid(&Finger::x,  &Finger::y);
    Metrics m;
    m.travel  = std::hypot(c.x - c0.x, c.y - c0.y);
    m.dSpread = spread(c, &Finger::x, &Finger::y) - spread(c0, &Finger::sx, &Finger::sy);
    return m;
}

void ThreeFingerFSM::tryClassify() {
    const Metrics m = measure();
    const float ds = std::abs(m.dSpread);
    if(std::max(m.travel, ds) < _cfg.decideDistance) return;

    if(!_cfg.swipeEnabled || m.travel <= _cfg.swipeRatio * ds) { 
        _state = State::Swallow; 
        return; 
    }

    _state = State::Swipe;
    int cur[6] = {
        _f[0].x, 
        _f[0].y,
        _f[1].x, 
        _f[1].y, 
        _f[2].x, 
        _f[2].y
    };
    for(auto& f : _f) { 
        f.x = f.rx = f.sx;
        f.y = f.ry = f.sy; 
    }
    
    emit(GestureState::Start);
    for(int i = 0; i < 3; ++i) { 
        _f[i].x = cur[2 * i]; 
        _f[i].y = cur[2 * i + 1]; 
    }
    emit(GestureState::Move);
}

bool ThreeFingerFSM::centroidMoved(int step) const {
    const P c = centroid(&Finger::x, &Finger::y);
    const P r = centroid(&Finger::rx, &Finger::ry);
    const float d = std::hypot(c.x - r.x, c.y - r.y);
    return d > 0.f && d >= float(step);
}

void ThreeFingerFSM::emit(GestureState gs) {
    const P c = centroid(&Finger::x, &Finger::y);
    const P r = centroid(&Finger::rx, &Finger::ry);
    const int cx = int(c.x); 
    const int cy = int(c.y); 
    const int rcx = int(r.x); 
    const int rcy = int(r.y);
    
    const int resx = lerp(cx, _driverWidth, _outputWidth);
    const int resy = lerp(cy, _driverHeight, _outputHeight);
    const int resdx = resx - lerp(rcx, _driverWidth, _outputWidth);
    const int resdy = resy - lerp(rcy, _driverHeight, _outputHeight);
    Gesture g;
    switch (_state) {
        case(State::Swipe): {
            g.type = Gestures::ThreeFingerSwipe;
            g.threeSwipe = {
                .state = gs, 
                .x = resx, 
                .y = resy,
                .dx = resdx,
                .dy = resdy
            };
        } break;
        case(State::Hold): {
            g.type = Gestures::ThreeFingerHold;
            g.threeHold = {
                .state = gs, 
                .x = resx, 
                .y = resy,
                .dx = resdx, 
                .dy = resdy
            };
        } break;
        default: return;
    }
    
    _recognizer.pushGesture(g);
    for(auto& f : _f) { 
        f.rx = f.x; 
        f.ry = f.y; 
    }
}

void ThreeFingerFSM::finish() {
    if (centroidMoved(0)) emit(GestureState::Move);
    emit(GestureState::End);
    _state = State::Idle;
}

void ThreeFingerFSM::emitTap() {
    Gesture g;
    g.type = Gestures::ThreeFingerTap;
    g.threeTap = {
        .x = lerp(_tapX, _driverWidth, _outputWidth), 
        .y = lerp(_tapY, _driverWidth, _outputWidth)
    };
    _recognizer.pushGesture(g);
}

void ThreeFingerFSM::emitDoubleTap() {
    Gesture g;
    g.type = Gestures::ThreeFingerDoubleTap;
    g.threeDTap = {
        .x = lerp(_tapX, _driverWidth, _outputWidth), 
        .y = lerp(_tapY, _driverWidth, _outputWidth)
    };
    _recognizer.pushGesture(g);
}

} // namespace GestLib
