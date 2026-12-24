// app/bench_panel.cpp - the hardware bench's side panel: its program, the part picked and the review; and its tooltips.
#include "app.hpp"

namespace dpapp {

namespace {
struct ModeText {
    const wchar_t *name, *says, *about;
};
const ModeText kModes[hw::kModeCount] = {
    {L"Off", L"The motors are switched off, and the arms swing.",
     L"Nothing drives the motors. The arms still feel them: the rotors turn along, their gears rub, and a stepper keeps hold."},
    {L"Hold", L"Each arm goes to its angle and stays there.",
     L"A PID controller on each joint takes the arms to the angles set here, or to where you drag the ring in the view."},
    {L"Balance", L"Swings the arms up and balances them on end.",
     L"Swings the pendulum up along a planned motion, catches it and keeps it upright with an optimal controller (LQR). One motor on the "
     L"shoulder is enough, if it can be asked for a torque."},
    {L"Follow", L"Both arms swing to and fro to the beat.",
     L"The arms follow a steady swing about their middles: the harder it is, the more it asks of the motors, the driver and the battery."},
    {L"Manual", L"You are the program: each motor does as told here.",
     L"Sends each motor the share of its voltage or torque set here (a servo: where to go), and does nothing else."},
};

const wchar_t* const kPortNames[hw::kPortCount][2] = {  // what a port is called, and what it is for
    {L"Power out", L"Feeds drivers, servos and computers."},
    {L"Power in", L"From a supply or a battery. Each part says which voltages it takes."},
    {L"Control out", L"What the computer tells the drivers and servos: a pulse width, steps, or messages on a bus."},
    {L"Control in", L"From the computer, which tells it what to do."},
    {L"Motor A", L"To the motor's leads."},
    {L"Motor B", L"To a second motor's leads."},
    {L"Motor leads", L"From a driver: a motor cannot be fed straight from a supply here."},
    {L"Shaft", L"Turns a joint, or is turned by it. Drag it to a joint of the pendulum, or onto the joint in the view."},
    {L"Shoulder", L"The upper bearing: a motor here turns arm 1, and carries both arms."},
    {L"Elbow", L"The bearing in ball 1: a motor here turns arm 2 against arm 1, and rides along with it."},
    {L"Angle out", L"What it measures, for the computer."},
    {L"Sensor inputs", L"The angles the program goes by: from encoders, sensors on the joints, or servos that report back."},
};

int family(int kind) { return kind == hw::kServo ? int{hw::kMotor} : kind; }

uint32_t levelColor(int level) {
    return level >= hw::kProblem ? theme::kBad : level == hw::kWarning ? theme::kWarn : level == hw::kNote ? theme::kAccent : theme::kGood;
}
}  // namespace

// ---- Readings ----------------------------------------------------------------------------------------------
App::LogRow App::benchMeans(double seconds) const {
    LogRow       m{};
    float        mean[4] = {};
    const double now = sim_.time();
    const auto   end = std::upper_bound(log_.begin(), log_.end(), now + 1e-9, [](double t, const LogRow& r) { return t < r.t; });
    int          n   = 0;
    for (auto r = end; r != log_.begin();) {
        --r;
        if (r->t < now - seconds) break;
        m.u1 += r->u1 * r->u1;
        m.u2 += r->u2 * r->u2;
        m.amps1 += r->amps1 * r->amps1;
        m.amps2 += r->amps2 * r->amps2;
        mean[0] += r->u1;
        mean[1] += r->u2;
        mean[2] += r->amps1;
        mean[3] += r->amps2;
        m.volts += r->volts;
        m.amps += r->amps;
        m.load += r->load;
        ++n;
    }
    if (n > 0) {
        const float by = 1.0f / static_cast<float>(n);
        float*      square[4] = {&m.u1, &m.u2, &m.amps1, &m.amps2};
        for (int i = 0; i < 4; ++i) {  // their size, with the sign if they have one for long enough
            const float size = std::sqrt(*square[i] * by);
            *square[i]       = mean[i] * by < -0.3f * size ? -size : size;
        }
        m.volts *= by;
        m.amps *= by;
        m.load *= by;
    }
    return m;
}

// What a joint's sensor tells: an encoder the joint's angle, a gyroscope the arm's.
double App::sensorReads(int joint) const {
    const bool ofArm = joint == 1 && benchRig_.axis[1].sense == hw::kSenseArm;
    return hwState_.a[joint].angle + (ofArm ? hwState_.a[0].angle : 0.0);
}

std::vector<App::Reading> App::partReadings(const hw::Part& p) const {
    std::vector<Reading> out;
    const hw::Item&      it   = p.info();
    auto                 amps = [](double a) { return wfmt(a < 0.0995 ? L"%.3f A" : a < 9.95 ? L"%.2f A" : L"%.1f A", a); };
    auto                 part = [](double x) { return static_cast<float>(std::clamp(x, 0.0, 1.0)); };
    auto                 rate = [](bool high, bool bad = false) { return bad ? hw::kProblem : high ? hw::kWarning : hw::kFine; };
    switch (it.kind) {
    case hw::kMotor:
    case hw::kServo:
        for (int j = 0; j < 2; ++j) {
            const hw::Axis&      a = benchRig_.axis[j];
            const hw::AxisState& s = hwState_.a[j];
            if (a.part != p.id) continue;
            const hw::Ability f      = hw::ability(benchRig_, j);
            const double      torque = std::fabs(j ? recent_.u2 : recent_.u1), current = std::fabs(j ? recent_.amps2 : recent_.amps1);
            const double      heat   = (s.winding - hw::kRoom) / std::max(1.0, a.hottest - hw::kRoom);
            out.push_back({L"Torque now", wfmt(torque < 0.995 ? L"%.3f N" U_DOT L"m" : L"%.2f N" U_DOT L"m", torque),
                           part(torque / std::max(f.peak > 0.0 ? f.peak : a.Kt * a.own, 1e-6)), rate(s.atLimit)});
            const double most = std::min(a.peak, a.own * (a.type == hw::tStepper ? 1.42 : 1.0));
            out.push_back({L"Current now", amps(current), part(current / std::max(most, 1e-6)), rate(a.type != hw::tStepper && current > a.steady)});
            out.push_back({L"Winding", s.burnt ? std::wstring(L"burnt out") : wfmt(L"%.0f" U_DEG L"C", s.winding), part(heat),
                           rate(heat > 0.7, s.burnt || heat > 0.95)});
        }
        break;
    case hw::kDriver:
        for (int j = 0; j < 2; ++j) {
            const hw::Axis&      a = benchRig_.axis[j];
            const hw::AxisState& s = hwState_.a[j];
            if (a.driver != p.id) continue;
            const double current = std::fabs(j ? recent_.amps2 : recent_.amps1);
            out.push_back({j ? L"To the elbow" : L"To the shoulder", amps(current), part(current / std::max(a.peak, 1e-6)),
                           rate(current > a.steady)});
            out.push_back({L"Chip", s.tripped ? std::wstring(L"tripped") : wfmt(L"%.0f%%", 100.0 * s.load / 1.6), part(s.load / 1.6),
                           rate(s.load > 1.1, s.tripped)});
        }
        break;
    case hw::kComputer: {
        const hw::Rig& r    = benchRig_;
        const double   load = r.busy / std::max(r.loop, 1e-9);
        out.push_back({L"Control loop", wfmt(L"%.0f Hz", 1.0 / std::max(r.loop, 1e-9)), -1.0f, rate(r.loop > 1.02 * r.wanted)});
        out.push_back({L"Busy", wfmt(L"%.0f%%", 100.0 * load), part(load), rate(load > 0.95)});
        auto us = [](double s) { return s >= 0.9995e-3 ? wfmt(L"%.1f ms", 1e3 * s) : wfmt(L"%.0f " U_MICRO L"s", 1e6 * s); };
        out.push_back({L"Reading, sums, telling", us(r.reads) + L", " + us(r.sums) + L", " + us(r.writes), -1.0f, hw::kFine});
        if (r.pulses > 5e-4) out.push_back({L"Counting pulses", wfmt(L"%.1f%%", 100.0 * r.pulses), part(r.pulses), rate(r.pulses > 0.25)});
        break;
    }
    case hw::kSensor:
        for (int j = 0; j < 2; ++j) {
            const hw::Axis& a = benchRig_.axis[j];
            if (a.sensorPart != p.id) continue;
            const double real = j == 0 ? sim_.state().th1 : sim_.state().th2 - (a.sense == hw::kSenseArm ? 0.0 : sim_.state().th1);
            const double seen = sensorReads(j);
            const double off  = std::fabs(wrapAngle(seen - real)) / hw::kDeg;
            out.push_back({L"Reads", wfmt(L"%.2f" U_DEG, writtenAngle(seen)), -1.0f, hw::kFine});
            out.push_back({L"Off by", wfmt(L"%.2f" U_DEG, off), part(off / 5.0), rate(off > 5.0)});
        }
        break;
    case hw::kPower:
        for (int i = 0; i < benchRig_.supplies; ++i) {
            const hw::Supply& s = benchRig_.supply[i];
            if (s.part != p.id) continue;
            const double volts = hwState_.volts[i] > 0.0 ? hwState_.volts[i] : s.volts, share = hwState_.amps[i] / std::max(s.amps, 1e-6);
            const double sag   = volts / std::max(s.volts, 1e-6);
            out.push_back({L"Voltage now", wfmt(L"%.2f V", volts), part(sag), rate(sag < 0.9, sag < 0.75)});
            out.push_back({L"Current now", amps(std::max(0.0, hwState_.amps[i])), part(share), rate(share > 0.85, share > 1.0)});
            if (s.charge > 0.0) {
                const double left = 1.0 - hwState_.used[i] / s.charge;
                out.push_back({L"Charge left", wfmt(L"%.1f%%", 100.0 * std::max(0.0, left)), part(left), rate(left < 0.2, left < 0.05)});
            }
        }
        break;
    default: break;
    }
    return out;
}

// What a part can do, in a line.
std::wstring App::itemFacts(const hw::Item& it, const double* v) const {
    int                n   = 0;
    const hw::Field*   f   = hw::fieldsOf(it.kind, n);
    auto               say = [&](int i) { return fieldText(f[i], v[i]); };
    const std::wstring dot = L"  " U_DOT L"  ";
    switch (it.kind) {
    case hw::kMotor:
    case hw::kServo: {
        std::wstring s = it.type == hw::tStepper ? L"holds " + say(hw::aTorque) + dot + say(hw::aAmps) + L" a phase"
                                                 : L"up to " + say(hw::aTorque) + dot + say(hw::aRpm) + dot + L"at " + say(hw::aVolts) + L", " +
                                                 say(hw::aAmps);
        if (it.kind == hw::kServo) s += dot + (v[hw::aRange] < 360.0 ? L"turns " + say(hw::aRange) : std::wstring(L"turns without end"));
        return s + dot + say(hw::aMass);
    }
    case hw::kDriver:
        return say(hw::dAmps) + L" for good, " + say(hw::dPeak) + L" for a moment" + dot + wfmt(L"%.3g to %.3g V", it.vMin, it.vMax) + dot +
               (it.control == hw::kVoltage ? L"sets the motor's voltage" : it.control == hw::kCurrent ? L"controls the motor's current"
                : L"makes steps");
    case hw::kComputer:
        return say(hw::cClock) + dot + (v[hw::cAdc] > 0.0 ? wfmt(L"analog input of %.0f bits", v[hw::cAdc]) : std::wstring(L"no analog input")) +
               dot + L"takes " +
               say(hw::cWatts);
    case hw::kSensor:
        return wfmt(L"%.0f steps a turn", v[hw::sCounts]) + dot + (v[hw::sNoise] > 0.0 ? L"noise " + say(hw::sNoise) : std::wstring(L"no noise")) +
               dot + L"off by up to " +
               say(hw::sError);
    case hw::kPower: return say(hw::pVolts) + dot + L"up to " + say(hw::pAmps) + dot +
        (v[hw::pCapacity] > 0.0 ? say(hw::pCapacity) : std::wstring(L"from the mains"));
    default: return L"";
    }
}

// ---- The panel ------------------------------------------------------------------------------------------------
void App::drawToggle(int id, float x, float y, float w, const std::wstring& label, bool on) {
    buttonRect_[id] = D2D1::RectF(x, y, x + w, y + 24.0f);
    const bool hot  = hoverButton_ == id;
    if (hot) fillRound(buttonRect_[id], 5.0f, hex(theme::kInk, 0.05f));
    const float left = x + 5.0f, cy = y + 12.0f;
    fillRound(D2D1::RectF(left, cy - 7.0f, left + 24.0f, cy + 7.0f), 7.0f, hex(on ? theme::kAccent : theme::kTrack, on && !hot ? 0.85f : 1.0f));
    disc(D2D1::Point2F(on ? left + 17.0f : left + 7.0f, cy), 5.0f, hex(on ? 0xFFFFFF : theme::light ? 0xFFFFFF : theme::kMuted));
    text(label, D2D1::RectF(left + 30.0f, y, x + w, y + 24.0f), kFontSmall, hex(hot || on ? theme::kText : theme::kMuted));
}

void App::drawBenchPanel(float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    for (int i = 0; i < kParamCount; ++i) sliderRow_[i] = sliderHit_[i] = sliderValue_[i] = D2D1_RECT_F{};
    for (int b = kBtnBench; b < kButtonCount; ++b) buttonRect_[b] = D2D1_RECT_F{};
    readBench();
    {  // the way back, and the files
        float right = R + 4.0f;
        drawGifLink(right, y - 4.0f);
        drawLink(kBtnPicture, right, y - 4.0f, L"Picture");
        drawLink(kBtnExportCsv, right, y - 4.0f, L"CSV" U_ELLIPSIS);
        drawLink(kBtnOpenSetup, right, y - 4.0f, L"Open" U_ELLIPSIS);
        drawLink(kBtnSaveSetup, right, y - 4.0f, L"Save" U_ELLIPSIS);
        const std::wstring back = L"\u2039  Pendulum";
        float              end  = L - 5.0f + textWidth(back, kFontSmall) + 10.0f;
        drawLink(kBtnBench, end, y - 4.0f, back);
        y += 24.0f;
    }
    {  // how it runs
        const wchar_t* label = L"RUNNING";
        uint32_t       color = theme::kGood;
        if (sim_.diverged()) label = L"UNSTABLE", color = theme::kBad;
        else if (dragBall_) label = L"DRAGGING", color = theme::kAccent;
        else if (paused_) label = L"PAUSED", color = theme::kWarn;
        else if (replay_) label = L"REPLAY", color = theme::kAccent;
        const D2D1_RECT_F pill = D2D1::RectF(L, y, L + 104.0f, y + 24.0f);
        fillRound(pill, 12.0f, hex(color, 0.13f));
        strokeRound(pill, 12.0f, hex(color, 0.45f));
        disc(D2D1::Point2F(L + 14.0f, y + 12.0f), 3.5f, hex(color));
        text(label, D2D1::RectF(L + 20.0f, y, pill.right - 4.0f, y + 24.0f), kFontBadge, hex(color));
        liveText(wfmt(paused_ ? L"t = %.2f s" : L"t = %.1f s", sim_.time()), D2D1::RectF(pill.right + 14.0f, y, R, y + 24.0f), kFontBody,
                 hex(theme::kText));
        const double joules = hwState_.joules;  // drawn from the supplies so far
        liveText(joules < 999.5 ? wfmt(L"%.0f J used", joules) : wfmt(L"%.2f Wh used", joules / 3600.0), D2D1::RectF(L, y, R, y + 24.0f),
                 kFontBodyRight, hex(theme::kMuted));
        y += 32.0f;
    }
    {
        const float          gap = 7.0f, bw = (R - L - 3.0f * gap) / 4.0f;
        const wchar_t* const labels[4] = {paused_ ? (replay_ ? L"Replay" : L"Resume") : L"Pause", L"Reset", L"Step", L"Trail"};
        for (int i = 0; i < 4; ++i) {
            const float bx = L + static_cast<float>(i) * (bw + gap);
            drawButton(kBtnPause + i, D2D1::RectF(bx, y, bx + bw, y + 28.0f), labels[i], i == 3 && showTrail_);
        }
        y += 31.0f;
        drawSlider(kTimeScale, y);
        y += 34.0f;
    }

    // The program
    drawSection(L"PROGRAM", y);
    const hw::Program& program = bench_.program;
    const int          mode    = std::clamp(program.mode, 0, hw::kModeCount - 1);
    if (const hw::Part* pc = bench_.computer())
        text(fitted(L"runs on the " + widen(pc->info().name), R - L - 90.0f, kFontSmall), D2D1::RectF(L + 90.0f, y - 26.0f, R, y - 8.0f),
             kFontSmallRight, hex(theme::kMuted));
    else text(L"no computer to run it", D2D1::RectF(L + 90.0f, y - 26.0f, R, y - 8.0f), kFontSmallRight, hex(theme::kWarn));
    {
        const float gap = 6.0f, bw = (R - L - static_cast<float>(hw::kModeCount - 1) * gap) / static_cast<float>(hw::kModeCount);
        for (int m = 0; m < hw::kModeCount; ++m) {
            const float bx = L + static_cast<float>(m) * (bw + gap);
            drawButton(kBtnBenchMode0 + m, D2D1::RectF(bx, y, bx + bw, y + 28.0f), kModes[m].name, m == mode);
        }
        y += 32.0f;
        text(kModes[mode].says, D2D1::RectF(L, y, R, y + 17.0f), kFontSmall, hex(theme::kMuted));
        y += 20.0f;
        auto show = [&](std::initializer_list<int> fields) {
            for (int f : fields) {
                drawSlider(kBench0 + f, y);
                y += 26.0f;
            }
        };
        if (mode == hw::mHold) show({hw::gTarget1, hw::gTarget2, hw::gSpeed});
        if (mode == hw::mFollow) show({hw::gTarget1, hw::gTarget2, hw::gSwing1, hw::gSwing2, hw::gBeat, hw::gPhase});
        if (mode == hw::mManual) show({hw::gManual1, hw::gManual2});
        if (mode != hw::mOff && mode != hw::mManual) {
            show({hw::gEffort, hw::gRate, hw::gFilter});
            if (!program.autoTune) show({hw::gKp1, hw::gKi1, hw::gKd1, hw::gKp2, hw::gKi2, hw::gKd2});
            y += 2.0f;
            const float w = (R - L + 10.0f) / 3.0f;
            drawToggle(kBtnBenchTune, L - 5.0f, y, w, L"Tunes itself", program.autoTune);
            drawToggle(kBtnBenchModel, L - 5.0f + w, y, w, L"Knows the arms", program.model);
            drawToggle(kBtnBenchSpare, L - 5.0f + 2.0f * w, y, w, L"Spares the parts", program.protect);
            y += 26.0f;
        }
        y += 8.0f;
    }

    drawBenchPart(y);
    drawReview(y);
}

// The part picked on the bench (or the pendulum, or a wire): its values and how it does.
void App::drawBenchPart(float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    if (wirePicked_) {
        const hw::Part *from = bench_.find(pickedWire_.from), *to = bench_.find(pickedWire_.to);
        drawSection(L"WIRE", y);
        float right = R + 4.0f;
        drawLink(kBtnBenchRemove, right, y - 27.0f, L"Unplug");
        if (from && to) {
            auto end = [&](const hw::Part& p, int port, const wchar_t* side) {
                disc(D2D1::Point2F(L + 6.0f, y + 10.0f), 5.0f, hex(portColor(pickedWire_.out)));
                text(fitted(widen(p.info().name), 170.0f, kFontKey), D2D1::RectF(L + 20.0f, y, R, y + 20.0f), kFontKey, hex(theme::kText));
                text(std::wstring(side) + kPortNames[port][0], D2D1::RectF(L, y, R, y + 20.0f), kFontSmallRight, hex(theme::kMuted));
                y += 22.0f;
            };
            line(D2D1::Point2F(L + 6.0f, y + 12.0f), D2D1::Point2F(L + 6.0f, y + 30.0f), hex(portColor(pickedWire_.out)), 2.5f);
            end(*from, pickedWire_.out, L"from: ");
            end(*to, pickedWire_.in, L"to: ");
        }
        text(L"Delete unplugs it. Drag either end to another port.", D2D1::RectF(L, y + 2.0f, R, y + 18.0f), kFontSmall, hex(theme::kMuted));
        y += 30.0f;
        return;
    }
    const hw::Part* p = pickedPart();
    if (!p) return;
    const hw::Item& it = p->info();
    if (p->id == 0) {
        drawSection(L"THE PENDULUM", y);
        const dp::Params& q = params_;
        text(wfmt(L"%.0f g to swing", 1000.0 * (q.arm[0].bobMass + q.arm[0].rodMass + q.arm[1].bobMass + q.arm[1].rodMass)),
             D2D1::RectF(L + 120.0f, y - 26.0f, R, y - 8.0f),
             kFontSmallRight, hex(theme::kMuted));
        for (int i = 0; i < kTimeScale; ++i) {
            drawSlider(i, y);
            y += 26.0f;
        }
        text(L"Click a part, on the bench or in the view, for its values.", D2D1::RectF(L, y + 3.0f, R, y + 19.0f), kFontSmall, hex(theme::kMuted));
        y += 30.0f;
        return;
    }
    const int      joint = bench_.jointOf(p->id);
    const bool     goes  = it.kind == hw::kMotor || it.kind == hw::kServo || it.kind == hw::kSensor;
    std::wstring   title;
    switch (it.kind) {
    case hw::kMotor:    title = L"MOTOR"; break;
    case hw::kServo:    title = L"SERVO"; break;
    case hw::kDriver:   title = L"DRIVER"; break;
    case hw::kComputer: title = L"COMPUTER"; break;
    case hw::kSensor:   title = L"SENSOR"; break;
    default:            title = p->v[hw::pCapacity] > 0.0 ? L"BATTERY" : L"POWER SUPPLY"; break;
    }
    if (goes) title += joint < 0 ? L", ON NO JOINT" : joint ? L" ON THE ELBOW" : L" ON THE SHOULDER";
    drawSection(title.c_str(), y);
    {
        float right = R + 4.0f;
        drawLink(kBtnBenchRemove, right, y - 27.0f, L"Remove");
        if (it.kind != hw::kComputer) drawLink(kBtnBenchCopy, right, y - 27.0f, L"Copy");
    }
    {  // which it is, between the arrows to the others of its kind
        const D2D1_RECT_F at[2] = {D2D1::RectF(L, y, L + 24.0f, y + 38.0f), D2D1::RectF(R - 24.0f, y, R, y + 38.0f)};
        drawButton(kBtnBenchPrev, at[0], L"\u2039", false);
        drawButton(kBtnBenchNext, at[1], L"\u203A", false);
        drawPartIcon(p->item, D2D1::RectF(L + 34.0f, y + 1.0f, L + 70.0f, y + 37.0f), 1.0f);
        const float tx = L + 80.0f, tw = R - 32.0f - tx;
        text(fitted(widen(it.name), tw, kFontHeading), D2D1::RectF(tx, y, R, y + 21.0f), kFontHeading, hex(theme::kText));
        text(fitted(widen(it.brief), tw, kFontSmall), D2D1::RectF(tx, y + 21.0f, R, y + 38.0f), kFontSmall, hex(theme::kMuted));
        y += 45.0f;
    }
    if (goes) {
        text(L"Mounted on", D2D1::RectF(L, y, L + 110.0f, y + 24.0f), kFontBody, hex(theme::kMuted));
        const float x0 = L + 112.0f, bw = 0.5f * (R - x0 - 6.0f);
        drawButton(kBtnBenchJoint0, D2D1::RectF(x0, y, x0 + bw, y + 24.0f), L"Shoulder", joint == 0);
        drawButton(kBtnBenchJoint1, D2D1::RectF(R - bw, y, R, y + 24.0f), L"Elbow", joint == 1);
        y += 29.0f;
    }
    int              n = 0, more = 0;
    const hw::Field* f = hw::fieldsOf(it.kind, n);
    for (int i = 0; i < n; ++i) {
        if (!hw::fieldApplies(it, i)) continue;
        if (!f[i].main) ++more;
        if (!f[i].main && !allValues_) continue;
        drawSlider(kBenchPart0 + i, y);
        y += 26.0f;
    }
    if (more > 0) {
        float right = R + 4.0f;
        drawLink(kBtnBenchAll, right, y, allValues_ ? std::wstring(L"Fewer values") : wfmt(L"%d more values", more));
        y += 22.0f;
    }
    y += 4.0f;
    // How it does. (Its bars line up with the sliders'.)
    const float x0 = L + 122.0f, x1 = R - 96.0f;
    for (const Reading& r : readings_) {
        const uint32_t color = r.level >= hw::kWarning ? levelColor(r.level) : theme::kAccent;
        text(r.label, D2D1::RectF(L, y, R, y + 20.0f), kFontBody, hex(theme::kMuted));
        if (r.share >= 0.0f) {
            fillRound(D2D1::RectF(x0, y + 7.0f, x1, y + 13.0f), 3.0f, hex(theme::kTrack));
            live_ = true;
            if (r.share > 0.005f) fillRound(D2D1::RectF(x0, y + 7.0f, x0 + std::max(6.0f, (x1 - x0) * r.share), y + 13.0f), 3.0f, hex(color));
            live_ = false;
        }
        liveText(r.value, D2D1::RectF(L, y, R, y + 20.0f), kFontValue, hex(r.level >= hw::kWarning ? levelColor(r.level) : theme::kText));
        y += 20.0f;
    }
    if (it.kind == hw::kMotor || it.kind == hw::kServo) {
        for (int j = 0; j < 2; ++j) {  // what the arms need of it, and what it has to give
            if (benchRig_.axis[j].part != p->id) continue;
            const hw::Ability a    = hw::ability(benchRig_, j);
            auto              nm   = [](double v) { return wfmt(v < 0.0995 ? L"%.3f" : v < 9.95 ? L"%.2f" : L"%.1f", v); };
            std::wstring      says = L"Holding the arms out level takes " + nm(a.need) + L" N" U_DOT L"m. It gives " + nm(a.steady) +
                                     L" for good and " + nm(a.peak) + L" for a moment.";
            if (a.peak <= 0.0) says = L"Holding the arms out level takes " + nm(a.need) + L" N" U_DOT L"m. Without power it gives nothing.";
            else if (a.need > a.peak) says += L" Too weak for that.";
            else if (a.seconds < 1e8)
                says += a.seconds < 90.0 ? wfmt(L" It lasts %.0f s.", a.seconds) : wfmt(L" It lasts %.0f min.", a.seconds / 60.0);
            y += 3.0f;
            for (const std::wstring& l : wrapText(says, R - L, kFontSmall)) {
                text(l, D2D1::RectF(L, y, R, y + 16.0f), kFontSmall, hex(theme::kMuted));
                y += 16.0f;
            }
        }
    }
    y += 10.0f;
}

void App::drawReview(float& y) {
    const float L = kPad, R = kPanelWidth - kPad;
    drawSection(L"REVIEW", y);
    int count[4] = {};
    for (const hw::Finding& f : findings_) ++count[std::clamp(f.level, 0, 3)];
    auto many = [](int n, const wchar_t* one) { return wfmt(n == 1 ? L"%d %ls" : L"%d %lss", n, one); };
    std::wstring sum = count[hw::kProblem] ? many(count[hw::kProblem], L"problem") : L"";
    if (count[hw::kWarning]) sum += (sum.empty() ? L"" : L", ") + many(count[hw::kWarning], L"warning");
    text(sum.empty() ? std::wstring(L"all is well") : sum, D2D1::RectF(L + 90.0f, y - 26.0f, R, y - 8.0f), kFontSmallRight,
         hex(levelColor(count[hw::kProblem] ? hw::kProblem : count[hw::kWarning] ? hw::kWarning : hw::kFine)));
    for (int i = 0; i < kBenchFindings && i < static_cast<int>(findings_.size()); ++i) {
        const hw::Finding&              f     = findings_[static_cast<size_t>(i)];
        const std::vector<std::wstring> lines = wrapText(widen(f.text), R - L - 18.0f, kFontSmall);
        const float                     h     = 16.0f * static_cast<float>(lines.size());
        const int                       id    = kBtnBenchFinding0 + i;
        if (f.part >= 0) buttonRect_[id] = D2D1::RectF(L - 6.0f, y - 2.0f, R + 6.0f, y + h + 3.0f);
        if (f.part >= 0 && hoverButton_ == id) fillRound(buttonRect_[id], 5.0f, hex(theme::kInk, 0.05f));
        disc(D2D1::Point2F(L + 5.0f, y + 8.5f), 3.8f, hex(levelColor(f.level)));
        for (const std::wstring& l : lines) {
            text(l, D2D1::RectF(L + 18.0f, y, R + 4.0f, y + 16.0f), kFontSmall, hex(theme::kText, f.level >= hw::kWarning ? 1.0f : 0.85f));
            y += 16.0f;
        }
        if (f.fix.kind != hw::Fix::None) {
            const std::wstring label = widen(f.fix.label);
            const int          b     = kBtnBenchFix0 + i;
            const D2D1_RECT_F  r     = D2D1::RectF(L + 18.0f, y + 3.0f, L + 18.0f + textWidth(label, kFontSmall) + 22.0f, y + 24.0f);
            buttonRect_[b]           = r;
            const bool hot = hoverButton_ == b, down = pressedButton_ == b && hot;
            fillRound(r, 5.0f, hex(theme::kAccent, down ? 0.34f : hot ? 0.26f : 0.14f));
            strokeRound(r, 5.0f, hex(theme::kAccent, hot ? 0.9f : 0.5f));
            text(label, r, kFontSmallCenter, hex(theme::kText));
            y += 27.0f;
        }
        y += 6.0f;
    }
    if (static_cast<int>(findings_.size()) > kBenchFindings) {
        text(wfmt(L"and %d more", static_cast<int>(findings_.size()) - kBenchFindings), D2D1::RectF(L + 18.0f, y, R, y + 16.0f), kFontSmall,
             hex(theme::kMuted));
        y += 18.0f;
    }
    y += 6.0f;
}

// ---- Tooltips ------------------------------------------------------------------------------------------------------
bool App::benchTip(int item, std::wstring& title, std::wstring& about, std::wstring& more, std::wstring& hint) const {
    if (item >= kTipSpot) {
        const Spot& s = hoverSpot_;
        switch (s.what) {
        case Spot::kTab: {
            static const wchar_t* const kTabs[7][2] = {
                {L"Rigs", L"Benches to start with, wired up and running."},
                {L"Motors", L"A motor by itself: it needs a driver for its current, and an encoder or a sensor to know its angle."},
                {L"Servos", L"Motor, gears, sensor and electronics in one: a servo needs only power and the computer's word."},
                {L"Drivers", L"Turn the computer's small signals into the motor's current: H-bridges for brushed motors, field-oriented control for "
                             L"brushless ones, choppers for steppers."},
                {L"Computers", L"Run the program: read the sensors, do the sums and tell the drivers, hundreds or thousands of times a second."},
                {L"Sensors", L"Tell the computer a joint's angle. On the joint they see past the gears' play; a motor's own encoder does not."},
                {L"Power", L"Supplies and batteries: their voltage limits the speed, their current the torque."}};
            title = kTabs[std::clamp(s.id, 0, 6)][0];
            about = kTabs[std::clamp(s.id, 0, 6)][1];
            return true;
        }
        case Spot::kTile: {
            if (shelfTab_ == 0) {
                const hw::Starter& r = hw::kStarters[std::clamp(s.id, 0, hw::kStarterCount - 1)];
                title = widen(r.name);
                about = widen(r.blurb);
                hint  = wfmt(L"Click it, or press %d", s.id + 1);
                return true;
            }
            const hw::Item& it = hw::kCatalogue[std::clamp(s.id, 0, hw::kItemCount - 1)];
            title = widen(it.name);
            about = widen(it.about);
            more  = itemFacts(it, it.v);
            const hw::Part* p = pickedPart();
            const bool swaps  = p && p->id != 0 && family(p->info().kind) == family(it.kind);
            hint = std::wstring(swaps ? L"Click: in place of the " + widen(p->info().name) : std::wstring(L"Click: add it, wired up")) + L"  " U_DOT
                   L"  drag it onto a joint, or anywhere on the bench";
            return true;
        }
        case Spot::kCard:
        case Spot::kBody: {
            const hw::Part* p = bench_.find(s.id);
            if (!p) return false;
            title = p->id ? widen(p->info().name) : setupName();
            about = widen(p->info().about);
            if (p->id) more = itemFacts(p->info(), p->v);
            int finding = -1;
            if (partLevel(p->id, finding) >= hw::kWarning)
                more += (more.empty() ? L"" : L"  " U_DOT L"  ") + widen(findings_[static_cast<size_t>(finding)].text);
            if (s.what == Spot::kBody)
                hint = bench_.jointOf(p->id) >= 0 ? L"Click: its values  " U_DOT L"  drag it to the other joint" : L"Click: its values";
            else if (p->id == 0) hint = L"Click: its arms, balls and bearings";
            else hint = L"Click: its values  " U_DOT L"  drag it about  " U_DOT L"  [ and ] change the model  " U_DOT L"  Delete";
            return true;
        }
        case Spot::kPort: {
            const hw::Part* p = bench_.find(s.id);
            if (!p || s.port < 0 || s.port >= hw::kPortCount) return false;
            title = kPortNames[s.port][0];
            about = kPortNames[s.port][1];
            hint  = bench_.into(s.id, s.port) ? L"Drag the wire away: onto another port, or nowhere to unplug it"
                                              : L"Drag from here to a port that lights up";
            return true;
        }
        case Spot::kWire: {
            if (s.id < 0 || s.id >= static_cast<int>(bench_.wires.size())) return false;
            const hw::Wire& w    = bench_.wires[static_cast<size_t>(s.id)];
            const hw::Part *from = bench_.find(w.from), *to = bench_.find(w.to);
            if (!from || !to) return false;
            title = widen(from->info().name) + L"  \u2192  " + widen(to->info().name);
            about = std::wstring(kPortNames[w.out][0]) + L" to " + kPortNames[w.in][0];
            hint  = L"Click it, then Delete unplugs it";
            return true;
        }
        case Spot::kTool: {
            static const wchar_t* const kSays[4][2] = {{L"Tidy up", L"Puts the cards in columns, in the order the power and the signals go."},
                                                       {L"Show all", L"Fits all the cards on the board."},
                                                       {L"Smaller", L"Zooms out."},
                                                       {L"Larger", L"Zooms in."}};
            title = kSays[std::clamp(s.id, 0, 3)][0];
            about = kSays[std::clamp(s.id, 0, 3)][1];
            hint  = s.id == 0 ? L"" : s.id == 1 ? L"Or double-click the board" : L"Or turn the wheel over it";
            return true;
        }
        case Spot::kScopeTab: {
            static const wchar_t* const kSays[4][2] = {
                {L"Angles", L"Where the arms are (0 hangs down, 180 points up) and, dashed, where the program wants them."},
                {L"Torques", L"What each motor turns its joint with, after its gears."},
                {L"Currents", L"What flows through each motor. It makes the torque, and the heat."},
                {L"Temperatures", L"Of the motors' windings: slow to rise, slow to cool. The dashed line is the most they stand."}};
            title = kSays[std::clamp(s.id, 0, 3)][0];
            about = kSays[std::clamp(s.id, 0, 3)][1];
            return true;
        }
        case Spot::kTarget:
            title = L"The target";
            about = L"Where the program wants the end of the arms.";
            hint  = L"Drag it: the arms go there";
            return true;
        default: return false;
        }
    }
    const int b = item - kTipButton;
    if (b >= kBtnBenchMode0 && b < kBtnBenchMode0 + hw::kModeCount) {
        title = kModes[b - kBtnBenchMode0].name;
        about = kModes[b - kBtnBenchMode0].about;
        return true;
    }
    if (b >= kBtnBenchFix0 && b < kBtnBenchFix0 + kBenchFindings) {
        const size_t i = static_cast<size_t>(b - kBtnBenchFix0);
        if (i >= findings_.size()) return false;
        const hw::Fix& fix = findings_[i].fix;
        title = widen(fix.label);
        if (fix.item >= 0 && fix.item < hw::kItemCount) {
            about = widen(hw::kCatalogue[fix.item].about);
            more  = itemFacts(hw::kCatalogue[fix.item], hw::kCatalogue[fix.item].v);
        } else {
            about = L"Puts it right.";
        }
        hint = L"Ctrl+Z takes it back";
        return true;
    }
    if (b >= kBtnBenchFinding0 && b < kBtnBenchFinding0 + kBenchFindings) return false;
    switch (b) {
    case kBtnBench:
        title = benchOpen_ ? L"Back to the pendulum" : L"Hardware bench";
        about = benchOpen_ ? L"The pendulum without hardware waits as you left it. The bench stays as it is too."
                           : L"Drive the pendulum with real motors, servos, drivers, computers, sensors and batteries: put them together, "
                             L"wire them up, change their values, and see whether it works.";
        hint = L"W";
        return true;
    case kBtnLab:
        title = L"Circuit lab";
        about = L"Draw circuits that work while you draw them: resistors, transistors, chips, motors, coils, and mini-computers such as a "
                L"Raspberry Pi with a program that you write. A scope, a spectrum and more show what they do.";
        hint = L"E";
        return true;
    case kBtnBenchTune:
        title = L"Tunes itself";
        about = L"The program works its controllers' gains out from the motors and the arms. Off: set them yourself, starting from what it found.";
        return true;
    case kBtnBenchModel:
        title = L"Knows the arms";
        about = L"The program knows the arms' lengths and masses, and gives the torque their weight and motion need by itself. "
                L"Off: the controllers only see how far off they are, and react.";
        return true;
    case kBtnBenchSpare:
        title = L"Spares the parts";
        about = L"The program eases off before a winding burns out and a gear breaks. Off: the motors give all they have, for as long as they last.";
        return true;
    case kBtnBenchPrev:
    case kBtnBenchNext:
        title = b == kBtnBenchPrev ? L"The model before it" : L"The next model";
        about = L"Swaps it for another of its kind. Its wires stay where they fit.";
        hint  = b == kBtnBenchPrev ? L"[" : L"]";
        return true;
    case kBtnBenchCopy:
        title = L"Another one";
        about = L"Adds the same part once more, with the same values.";
        hint  = L"Ctrl+D";
        return true;
    case kBtnBenchRemove:
        title = wirePicked_ ? L"Unplug the wire" : L"Take it off the bench";
        hint  = L"Delete  " U_DOT L"  Ctrl+Z brings it back";
        return true;
    case kBtnBenchAll:
        title = allValues_ ? L"Fewer values" : L"All its values";
        about = L"What the data sheet leaves for later: friction, play, inertia, resistance, how it heats up.";
        return true;
    case kBtnBenchJoint0:
    case kBtnBenchJoint1:
        title = b == kBtnBenchJoint0 ? L"On the shoulder" : L"On the elbow";
        about = b == kBtnBenchJoint0 ? L"It turns arm 1, and carries both arms and the elbow's motor."
                                     : L"It turns arm 2 against arm 1, and rides on arm 1's end.";
        hint  = L"Or drag it there in the view";
        return true;
    default: return false;
    }
}

}  // namespace dpapp
