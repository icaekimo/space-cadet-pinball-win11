#include "physics.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <sstream>

namespace pinball {

namespace {

constexpr float PI = 3.14159265358979323846f;
constexpr float DEG2RAD = PI / 180.0f;
constexpr float PLAYFIELD_CENTER_X = 252.0f;

constexpr const char* RANK_TITLES[] = {
    "CADET",
    "ENSIGN",
    "LIEUTENANT",
    "CAPTAIN",
    "LT. COMMANDER",
    "COMMANDER",
    "COMMODORE",
    "ADMIRAL",
    "FLEET ADMIRAL"
};

constexpr int64_t RANK_THRESHOLDS[] = {
    0,
    25000,
    75000,
    150000,
    300000,
    550000,
    900000,
    1400000,
    2200000
};

inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
inline float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline float lengthSq(Vec2 v) { return v.x * v.x + v.y * v.y; }
inline float length(Vec2 v) { return std::sqrt(lengthSq(v)); }

inline Vec2 normalize(Vec2 v) {
    float len = length(v);
    if (len > 1e-6f) {
        return {v.x / len, v.y / len};
    }
    return {0.0f, -1.0f};
}

inline float clampf(float v, float lo, float hi) {
    if (!std::isfinite(v)) return lo;
    return std::max(lo, std::min(hi, v));
}

inline bool isFiniteVec(Vec2 v) {
    return std::isfinite(v.x) && std::isfinite(v.y);
}

// Evaluate piecewise linear + smooth Catmull-like curve for the elevated Hyperspace Ramp
static const Vec2 RAMP_WAYPOINTS[] = {
    {72.0f, 345.0f},
    {52.0f, 245.0f},
    {62.0f, 150.0f},
    {125.0f, 82.0f},
    {252.0f, 54.0f},
    {385.0f, 88.0f},
    {448.0f, 172.0f},
    {442.0f, 295.0f},
    {355.0f, 415.0f},
    {215.0f, 495.0f},
    {110.0f, 560.0f},
    {77.0f, 638.0f}
};
constexpr int RAMP_WP_COUNT = static_cast<int>(sizeof(RAMP_WAYPOINTS) / sizeof(RAMP_WAYPOINTS[0]));

} // namespace

Vec2 PinballGame::rampPointAt(float t) {
    t = clampf(t, 0.0f, 1.0f);
    float scaled = t * static_cast<float>(RAMP_WP_COUNT - 1);
    int idx = static_cast<int>(scaled);
    if (idx >= RAMP_WP_COUNT - 1) {
        return RAMP_WAYPOINTS[RAMP_WP_COUNT - 1];
    }
    float localT = scaled - static_cast<float>(idx);

    // Catmull-Rom spline for silky curved rail flight
    int i0 = std::max(0, idx - 1);
    int i1 = idx;
    int i2 = std::min(RAMP_WP_COUNT - 1, idx + 1);
    int i3 = std::min(RAMP_WP_COUNT - 1, idx + 2);

    Vec2 p0 = RAMP_WAYPOINTS[i0];
    Vec2 p1 = RAMP_WAYPOINTS[i1];
    Vec2 p2 = RAMP_WAYPOINTS[i2];
    Vec2 p3 = RAMP_WAYPOINTS[i3];

    float t2 = localT * localT;
    float t3 = t2 * localT;

    Vec2 out;
    out.x = 0.5f * ((2.0f * p1.x) +
                    (-p0.x + p2.x) * localT +
                    (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2 +
                    (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3);
    out.y = 0.5f * ((2.0f * p1.y) +
                    (-p0.y + p2.y) * localT +
                    (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2 +
                    (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3);
    return out;
}

PinballGame::PinballGame() {
    buildTableGeometry();
    resetGame();
}

void PinballGame::buildTableGeometry() {
    walls_.clear();

    auto addWall = [this](Vec2 a, Vec2 b, float rest = 0.55f, bool visible = true) {
        WallSegment w;
        w.a = a;
        w.b = b;
        w.restitution = rest;
        w.visible = visible;
        walls_.push_back(w);
    };

    // 1. Top elliptical outer dome: center (270, 185), rx=248, ry=160
    constexpr int DOME_SEGS = 36;
    const float domeCx = 270.0f;
    const float domeCy = 185.0f;
    const float domeRx = 248.0f;
    const float domeRy = 160.0f;

    Vec2 prev{domeCx + domeRx, domeCy}; // (518, 185)
    for (int i = 1; i <= DOME_SEGS; ++i) {
        float theta = PI * static_cast<float>(i) / static_cast<float>(DOME_SEGS);
        Vec2 cur{domeCx + domeRx * std::cos(theta), domeCy - domeRy * std::sin(theta)};
        addWall(prev, cur, 0.52f, true);
        prev = cur;
    }

    // 2. Outer right wall (shooter lane right boundary) & shooter floor
    addWall({518.0f, 185.0f}, {518.0f, 838.0f}, 0.45f, true);
    addWall({482.0f, 838.0f}, {518.0f, 838.0f}, 0.20f, true);

    // 3. Shooter lane inner divider wall + smooth curved top exit
    addWall({482.0f, 838.0f}, {482.0f, 200.0f}, 0.52f, true);
    // Short inner guide curving gently along shooter lane top
    {
        Vec2 pPrev{482.0f, 200.0f};
        for (int i = 1; i <= 5; ++i) {
            float theta = (30.0f * DEG2RAD) * static_cast<float>(i) / 5.0f;
            Vec2 pCur{domeCx + 212.0f * std::cos(theta), domeCy - 124.0f * std::sin(theta)};
            addWall(pPrev, pCur, 0.52f, true);
            pPrev = pCur;
        }
        // One-way gate across top of shooter lane so launched balls enter playfield and cannot fall back in
        // Outer dome at theta = 32 deg
        float gTheta = 32.0f * DEG2RAD;
        Vec2 outerGatePt{domeCx + domeRx * std::cos(gTheta), domeCy - domeRy * std::sin(gTheta)};
        WallSegment gate;
        gate.a = pPrev;
        gate.b = outerGatePt;
        gate.restitution = 0.55f;
        gate.isOneWay = true;
        // Normal pointing up-left (direction ball travels when exiting shooter lane)
        gate.allowedNormal = normalize({-0.80f, -0.60f});
        gate.visible = true;
        walls_.push_back(gate);
    }

    // 4. Outer left wall & drop target alcove bevels
    addWall({22.0f, 185.0f}, {22.0f, 402.0f}, 0.55f, true);
    addWall({22.0f, 402.0f}, {42.0f, 416.0f}, 0.55f, true);
    addWall({42.0f, 416.0f}, {42.0f, 540.0f}, 0.55f, true); // Backing wall behind drop targets
    addWall({42.0f, 540.0f}, {22.0f, 558.0f}, 0.55f, true);
    addWall({22.0f, 558.0f}, {22.0f, 742.0f}, 0.55f, true);

    // 5. Lower drain funnel walls
    addWall({22.0f, 742.0f}, {184.0f, 855.0f}, 0.45f, true);
    addWall({482.0f, 742.0f}, {320.0f, 855.0f}, 0.45f, true);
    addWall({184.0f, 855.0f}, {184.0f, 920.0f}, 0.30f, false);
    addWall({320.0f, 855.0f}, {320.0f, 920.0f}, 0.30f, false);

    // 6. Upper rollover lane dividers (3 lanes: x=192, 248, 304)
    addWall({164.0f, 114.0f}, {164.0f, 166.0f}, 0.60f, true);
    addWall({220.0f, 114.0f}, {220.0f, 166.0f}, 0.60f, true);
    addWall({276.0f, 114.0f}, {276.0f, 166.0f}, 0.60f, true);
    addWall({332.0f, 114.0f}, {332.0f, 166.0f}, 0.60f, true);

    // 7. Hyperspace ramp left inner guide rail (funnels shots cleanly up into ramp entry at (72, 345))
    addWall({112.0f, 232.0f}, {114.0f, 355.0f}, 0.55f, true);
    addWall({112.0f, 232.0f}, {132.0f, 198.0f}, 0.55f, true);

    // 8. Right mid-field deflector wing (guides shots smoothly toward wormhole or bumpers)
    addWall({482.0f, 368.0f}, {458.0f, 405.0f}, 0.60f, true);
    addWall({458.0f, 405.0f}, {482.0f, 465.0f}, 0.60f, true);

    // 9. Left & Right Outlane / Inlane Dividers + Flipper Feeder Guides
    addWall({58.0f, 608.0f}, {58.0f, 718.0f}, 0.50f, true);
    addWall({58.0f, 718.0f}, {154.0f, 784.0f}, 0.45f, true);

    addWall({446.0f, 608.0f}, {446.0f, 718.0f}, 0.50f, true);
    addWall({446.0f, 718.0f}, {350.0f, 784.0f}, 0.45f, true);

    // 10. Left Slingshot Triangle (active kicker on diagonal face)
    {
        WallSegment active;
        active.a = {96.0f, 592.0f};
        active.b = {156.0f, 712.0f};
        active.restitution = 1.05f;
        active.isSlingshot = true;
        active.slingshotId = 0;
        walls_.push_back(active);

        addWall({96.0f, 592.0f}, {96.0f, 682.0f}, 0.55f, true);
        addWall({96.0f, 682.0f}, {156.0f, 712.0f}, 0.55f, true);
    }

    // 11. Right Slingshot Triangle (mirror around PLAYFIELD_CENTER_X = 252)
    {
        WallSegment active;
        active.a = {408.0f, 592.0f};
        active.b = {348.0f, 712.0f};
        active.restitution = 1.05f;
        active.isSlingshot = true;
        active.slingshotId = 1;
        walls_.push_back(active);

        addWall({408.0f, 592.0f}, {408.0f, 682.0f}, 0.55f, true);
        addWall({408.0f, 682.0f}, {348.0f, 712.0f}, 0.55f, true);
    }

    // 12. Bumpers (Space Cadet reactor cluster)
    bumpers_.clear();
    bumpers_.push_back({{182.0f, 248.0f}, 24.0f, 690.0f, 500, 0.0f, 0}); // Cyan
    bumpers_.push_back({{322.0f, 244.0f}, 24.0f, 690.0f, 500, 0.0f, 1}); // Magenta
    bumpers_.push_back({{252.0f, 326.0f}, 26.0f, 740.0f, 750, 0.0f, 2}); // Gold Supernova
    bumpers_.push_back({{384.0f, 308.0f}, 21.0f, 660.0f, 600, 0.0f, 3}); // Emerald Warp

    // 13. Flippers (symmetrical around x = 252)
    flippers_[0].pivot = {156.0f, 788.0f};
    flippers_[0].length = 74.0f;
    flippers_[0].baseRadius = 11.0f;
    flippers_[0].tipRadius = 7.0f;
    flippers_[0].restAngle = 26.0f * DEG2RAD;
    flippers_[0].activeAngle = -29.0f * DEG2RAD;
    flippers_[0].angle = flippers_[0].restAngle;
    flippers_[0].prevAngle = flippers_[0].restAngle;
    flippers_[0].isRight = false;

    flippers_[1].pivot = {348.0f, 788.0f};
    flippers_[1].length = 74.0f;
    flippers_[1].baseRadius = 11.0f;
    flippers_[1].tipRadius = 7.0f;
    flippers_[1].restAngle = (180.0f - 26.0f) * DEG2RAD;
    flippers_[1].activeAngle = (180.0f + 29.0f) * DEG2RAD;
    flippers_[1].angle = flippers_[1].restAngle;
    flippers_[1].prevAngle = flippers_[1].restAngle;
    flippers_[1].isRight = true;

    // 14. Drop Targets (3 energy cells along mid-left wall)
    dropTargets_[0] = {{47.0f, 420.0f}, {47.0f, 452.0f}, {1.0f, 0.0f}, false, 0.0f};
    dropTargets_[1] = {{47.0f, 462.0f}, {47.0f, 494.0f}, {1.0f, 0.0f}, false, 0.0f};
    dropTargets_[2] = {{47.0f, 504.0f}, {47.0f, 536.0f}, {1.0f, 0.0f}, false, 0.0f};

    // 15. Upper Rollover Sensors
    rollovers_[0] = {{192.0f, 140.0f}, 15.0f, false, false, 0.0f};
    rollovers_[1] = {{248.0f, 140.0f}, 15.0f, false, false, 0.0f};
    rollovers_[2] = {{304.0f, 140.0f}, 15.0f, false, false, 0.0f};
}

void PinballGame::resetGame() {
    mode_ = GameMode::Attract;
    score_ = 0;
    ballNumber_ = 1;
    maxBalls_ = 3;
    multiplier_ = 1;
    bumperHits_ = 0;
    bumperLevel_ = 1;
    rampShots_ = 0;
    comboCount_ = 0;
    comboTimer_ = 0.0f;

    plungerCharge_ = 0.0f;
    prevPlungerHold_ = false;
    prevLeftFlipper_ = false;
    prevRightFlipper_ = false;
    prevNudgeLeft_ = false;
    prevNudgeRight_ = false;
    prevNudgeUp_ = false;

    kickbackArmed_ = true;
    kickbackFlash_ = 0.0f;
    ballSaveTimer_ = 0.0f;
    gravityPostTimer_ = 0.0f;
    slingshotFlash_[0] = 0.0f;
    slingshotFlash_[1] = 0.0f;
    wormholeFlash_ = 0.0f;
    wormholeCooldown_ = 0.0f;
    rampGlowTimer_ = 0.0f;
    rampCooldown_ = 0.0f;
    wallSoundCooldown_ = 0.0f;

    tiltHeat_ = 0.0f;
    tiltWarnings_ = 0;
    tilted_ = false;
    nudgeCooldown_ = 0.0f;
    shakeTimer_ = 0.0f;
    shakeAmp_ = 0.0f;
    shakeX_ = 0.0f;
    shakeY_ = 0.0f;

    accumulator_ = 0.0f;
    particles_.clear();
    floatingScores_.clear();

    for (auto& t : dropTargets_) {
        t.down = false;
        t.flashTimer = 0.0f;
    }
    for (auto& r : rollovers_) {
        r.lit = false;
        r.ballInside = false;
        r.flashTimer = 0.0f;
    }
    for (auto& b : bumpers_) {
        b.flashTimer = 0.0f;
    }

    spawnBallInShooter(false);
    bannerText_ = "SPACE CADET READY - PRESS SPACE";
    bannerTimer_ = 0.0f;
}

void PinballGame::startNewGame() {
    resetGame();
    mode_ = GameMode::Playing;
    showBanner("BALL 1 - LAUNCH!", 2.5f);
    pushSound(SoundEvent::NewGame);
}

void PinballGame::togglePause() {
    if (mode_ == GameMode::Playing) {
        mode_ = GameMode::Paused;
        showBanner("PAUSED", 9999.0f);
    } else if (mode_ == GameMode::Paused) {
        mode_ = GameMode::Playing;
        showBanner("RESUMED", 1.2f);
    }
}

void PinballGame::spawnBallInShooter(bool isBallSaveRelauch) {
    ball_ = Ball{};
    ball_.pos = {500.0f, 808.0f};
    ball_.vel = {0.0f, 0.0f};
    ball_.inShooterLane = true;
    ball_.active = true;
    ball_.onRamp = false;
    ball_.inWormhole = false;
    ball_.stuckAnchor = ball_.pos;
    ball_.stuckTimer = 0.0f;
    ball_.trailCount = 0;

    plungerCharge_ = 0.0f;
    tilted_ = false;
    tiltWarnings_ = 0;
    tiltHeat_ = 0.0f;
    wormholeCooldown_ = 0.0f;
    rampCooldown_ = 0.0f;

    if (isBallSaveRelauch) {
        // Auto-launch ball right back into action
        ball_.vel = {0.0f, -1480.0f};
        ballSaveTimer_ = 0.0f; // Save consumed
        pushSound(SoundEvent::PlungerLaunch);
    } else {
        kickbackArmed_ = true;
        ballSaveTimer_ = 12.0f; // 12 seconds of Re-Entry Shield once launched
    }
}

void PinballGame::setHighScore(int64_t score) {
    if (score > highScore_ && score <= 9999999999LL) {
        highScore_ = score;
    }
}

int64_t PinballGame::parseHighScoreText(const std::string& raw) {
    if (raw.empty()) return 0;
    // Trim whitespace and accept only the first clean non-negative integer line/token
    size_t i = 0;
    while (i < raw.size() && std::isspace(static_cast<unsigned char>(raw[i]))) {
        ++i;
    }
    if (i >= raw.size()) return 0;
    // Reject negative signs or non-digit leading characters
    if (!std::isdigit(static_cast<unsigned char>(raw[i]))) return 0;

    int64_t val = 0;
    constexpr int64_t MAX_VALID_SCORE = 9999999999LL;
    bool hasDigits = false;
    while (i < raw.size() && std::isdigit(static_cast<unsigned char>(raw[i]))) {
        hasDigits = true;
        int digit = raw[i] - '0';
        if (val > (MAX_VALID_SCORE - digit) / 10) {
            return MAX_VALID_SCORE;
        }
        val = val * 10 + digit;
        ++i;
    }
    if (!hasDigits) return 0;
    // Ensure remaining characters are only whitespace (reject corrupted trailing garbage like "123abc")
    while (i < raw.size()) {
        if (!std::isspace(static_cast<unsigned char>(raw[i]))) {
            return 0;
        }
        ++i;
    }
    return val;
}

std::string PinballGame::serializeHighScore(int64_t score) {
    if (score < 0) score = 0;
    if (score > 9999999999LL) score = 9999999999LL;
    return std::to_string(score) + "\n";
}

std::vector<SoundEvent> PinballGame::consumeSounds() {
    std::vector<SoundEvent> out;
    out.swap(soundQueue_);
    return out;
}

int PinballGame::rankIndex() const {
    int rank = 0;
    constexpr int count = static_cast<int>(sizeof(RANK_THRESHOLDS) / sizeof(RANK_THRESHOLDS[0]));
    for (int i = 0; i < count; ++i) {
        if (score_ >= RANK_THRESHOLDS[i]) {
            rank = i;
        }
    }
    return rank;
}

const char* PinballGame::rankTitle() const {
    return RANK_TITLES[rankIndex()];
}

float PinballGame::randFloat() {
    // xorshift32 deterministic PRNG
    uint32_t x = rngState_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState_ = x ? x : 0x5A17CAFEu;
    return static_cast<float>(rngState_ & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

void PinballGame::pushSound(SoundEvent ev) {
    if (soundQueue_.size() < 32) {
        soundQueue_.push_back(ev);
    }
}

void PinballGame::showBanner(const std::string& text, float duration) {
    bannerText_ = text;
    bannerTimer_ = duration;
}

void PinballGame::addScore(int64_t basePoints, Vec2 popupPos, uint32_t color, bool applyMultiplier) {
    if (tilted_) return;
    int64_t gained = applyMultiplier ? (basePoints * static_cast<int64_t>(multiplier_)) : basePoints;
    if (gained <= 0) return;

    int prevRank = rankIndex();
    score_ += gained;
    if (score_ > 9999999999LL) score_ = 9999999999LL;
    if (score_ > highScore_) {
        highScore_ = score_;
    }

    int newRank = rankIndex();
    if (newRank > prevRank) {
        showBanner(std::string("PROMOTED: ") + RANK_TITLES[newRank] + "!", 2.8f);
        pushSound(SoundEvent::MultiplierUp);
    }

    if (floatingScores_.size() < 24) {
        FloatingScore fs;
        fs.pos = popupPos;
        fs.text = "+" + std::to_string(gained);
        fs.life = 0.85f;
        fs.maxLife = 0.85f;
        fs.color = color;
        floatingScores_.push_back(fs);
    }
}

void PinballGame::emitParticles(Vec2 pos, uint32_t color, int count, float speedMin, float speedMax) {
    for (int i = 0; i < count; ++i) {
        if (particles_.size() >= 180) break;
        float angle = randFloat() * 2.0f * PI;
        float spd = speedMin + randFloat() * (speedMax - speedMin);
        Particle p;
        p.pos = pos;
        p.vel = {std::cos(angle) * spd, std::sin(angle) * spd};
        p.maxLife = 0.25f + randFloat() * 0.35f;
        p.life = p.maxLife;
        p.size = 2.0f + randFloat() * 3.0f;
        p.color = color;
        particles_.push_back(p);
    }
}

void PinballGame::triggerNudge(float dirX, float dirY) {
    if (mode_ != GameMode::Playing || tilted_ || nudgeCooldown_ > 0.0f) return;
    if (ball_.inShooterLane || ball_.onRamp || ball_.inWormhole) return;
    if (!std::isfinite(dirX) || !std::isfinite(dirY)) return;

    Vec2 d = normalize({dirX, dirY});
    ball_.vel.x += d.x * 165.0f;
    ball_.vel.y += d.y * 165.0f;
    nudgeCooldown_ = 0.25f;

    shakeTimer_ = 0.16f;
    shakeAmp_ = 6.5f;
    tiltHeat_ += 1.0f;

    if (tiltHeat_ >= 2.85f) {
        tilted_ = true;
        tiltWarnings_ = 3;
        showBanner("TILT! FLIPPERS LOCKED", 3.5f);
        pushSound(SoundEvent::TiltLocked);
    } else if (tiltHeat_ >= 1.75f) {
        tiltWarnings_ = std::min(2, tiltWarnings_ + 1);
        showBanner("DANGER! TILT WARNING", 1.8f);
        pushSound(SoundEvent::TiltWarning);
    } else {
        pushSound(SoundEvent::Nudge);
    }
}

void PinballGame::rotateRollovers(bool right) {
    if (right) {
        bool last = rollovers_[2].lit;
        rollovers_[2].lit = rollovers_[1].lit;
        rollovers_[1].lit = rollovers_[0].lit;
        rollovers_[0].lit = last;
    } else {
        bool first = rollovers_[0].lit;
        rollovers_[0].lit = rollovers_[1].lit;
        rollovers_[1].lit = rollovers_[2].lit;
        rollovers_[2].lit = first;
    }
}

void PinballGame::update(float dt, const InputState& input) {
    if (!std::isfinite(dt) || dt <= 0.0f) return;
    // Clamp large frame spikes so simulation never explodes after alt-tab or lag
    float clampedDt = std::min(dt, 0.10f);
    elapsedTime_ += clampedDt;

    if (mode_ == GameMode::Attract || mode_ == GameMode::GameOver) {
        updateParticles(clampedDt);
        return;
    }
    if (mode_ == GameMode::Paused) {
        return;
    }

    accumulator_ += clampedDt;
    int maxSteps = 6;
    while (accumulator_ >= FIXED_DT && maxSteps-- > 0) {
        stepFixed(FIXED_DT, input);
        accumulator_ -= FIXED_DT;
    }
}

void PinballGame::stepFixed(float dt, const InputState& input) {
    // Decay visual timers & cooldowns
    if (bannerTimer_ > 0.0f) bannerTimer_ = std::max(0.0f, bannerTimer_ - dt);
    if (kickbackFlash_ > 0.0f) kickbackFlash_ = std::max(0.0f, kickbackFlash_ - dt);
    if (wormholeFlash_ > 0.0f) wormholeFlash_ = std::max(0.0f, wormholeFlash_ - dt);
    if (wormholeCooldown_ > 0.0f) wormholeCooldown_ = std::max(0.0f, wormholeCooldown_ - dt);
    if (rampGlowTimer_ > 0.0f) rampGlowTimer_ = std::max(0.0f, rampGlowTimer_ - dt);
    if (rampCooldown_ > 0.0f) rampCooldown_ = std::max(0.0f, rampCooldown_ - dt);
    if (wallSoundCooldown_ > 0.0f) wallSoundCooldown_ = std::max(0.0f, wallSoundCooldown_ - dt);
    if (nudgeCooldown_ > 0.0f) nudgeCooldown_ = std::max(0.0f, nudgeCooldown_ - dt);
    if (comboTimer_ > 0.0f) {
        comboTimer_ -= dt;
        if (comboTimer_ <= 0.0f) {
            comboTimer_ = 0.0f;
            comboCount_ = 0;
        }
    }
    if (!ball_.inShooterLane && ballSaveTimer_ > 0.0f) {
        ballSaveTimer_ = std::max(0.0f, ballSaveTimer_ - dt);
    }
    if (gravityPostTimer_ > 0.0f) {
        gravityPostTimer_ = std::max(0.0f, gravityPostTimer_ - dt);
    }
    for (int i = 0; i < 2; ++i) {
        if (slingshotFlash_[i] > 0.0f) slingshotFlash_[i] = std::max(0.0f, slingshotFlash_[i] - dt);
    }
    for (auto& b : bumpers_) {
        if (b.flashTimer > 0.0f) b.flashTimer = std::max(0.0f, b.flashTimer - dt);
    }
    for (auto& t : dropTargets_) {
        if (t.flashTimer > 0.0f) t.flashTimer = std::max(0.0f, t.flashTimer - dt);
    }
    for (auto& r : rollovers_) {
        if (r.flashTimer > 0.0f) r.flashTimer = std::max(0.0f, r.flashTimer - dt);
    }

    // Decay tilt heat & screen shake
    if (tiltHeat_ > 0.0f && !tilted_) {
        tiltHeat_ = std::max(0.0f, tiltHeat_ - 0.55f * dt);
        if (tiltHeat_ < 0.2f) tiltWarnings_ = 0;
    }
    if (shakeTimer_ > 0.0f) {
        shakeTimer_ = std::max(0.0f, shakeTimer_ - dt);
        float frac = shakeTimer_ / 0.16f;
        shakeX_ = (randFloat() * 2.0f - 1.0f) * shakeAmp_ * frac;
        shakeY_ = (randFloat() * 2.0f - 1.0f) * shakeAmp_ * frac;
    } else {
        shakeX_ = 0.0f;
        shakeY_ = 0.0f;
    }

    // Edge-triggered flipper audio & rollover lane-change
    bool leftCmd = !tilted_ && input.leftFlipper;
    bool rightCmd = !tilted_ && input.rightFlipper;
    if (leftCmd && !prevLeftFlipper_) {
        pushSound(SoundEvent::FlipperUp);
        rotateRollovers(false);
    } else if (!leftCmd && prevLeftFlipper_) {
        pushSound(SoundEvent::FlipperDown);
    }
    if (rightCmd && !prevRightFlipper_) {
        pushSound(SoundEvent::FlipperUp);
        rotateRollovers(true);
    } else if (!rightCmd && prevRightFlipper_) {
        pushSound(SoundEvent::FlipperDown);
    }
    prevLeftFlipper_ = leftCmd;
    prevRightFlipper_ = rightCmd;
    flippers_[0].pressed = leftCmd;
    flippers_[1].pressed = rightCmd;

    // Edge-triggered nudges
    if (input.nudgeLeft && !prevNudgeLeft_) triggerNudge(-1.0f, -0.35f);
    if (input.nudgeRight && !prevNudgeRight_) triggerNudge(1.0f, -0.35f);
    if (input.nudgeUp && !prevNudgeUp_) triggerNudge(0.0f, -1.0f);
    prevNudgeLeft_ = input.nudgeLeft;
    prevNudgeRight_ = input.nudgeRight;
    prevNudgeUp_ = input.nudgeUp;

    // Plunger charging & release
    bool ballOnPlunger = ball_.inShooterLane && ball_.pos.x > 480.0f && ball_.pos.y > 760.0f && std::fabs(ball_.vel.y) < 120.0f;
    if (input.mousePlungerCharge >= 0.0f && std::isfinite(input.mousePlungerCharge)) {
        plungerCharge_ = clampf(input.mousePlungerCharge, 0.0f, 1.0f);
        prevPlungerHold_ = true;
    } else if (input.plungerHold) {
        plungerCharge_ = clampf(plungerCharge_ + dt * 0.95f, 0.0f, 1.0f);
        prevPlungerHold_ = true;
    } else if (prevPlungerHold_) {
        // Released!
        if (ballOnPlunger && plungerCharge_ > 0.05f) {
            float jitter = 0.985f + randFloat() * 0.03f;
            float launchSpeed = (520.0f + plungerCharge_ * 1240.0f) * jitter;
            ball_.vel.x = 0.0f;
            ball_.vel.y = -launchSpeed;
            pushSound(SoundEvent::PlungerLaunch);
            emitParticles({500.0f, 820.0f}, 0xFF00E5FF, 14, 60.0f, 220.0f);
        }
        plungerCharge_ = 0.0f;
        prevPlungerHold_ = false;
    } else {
        plungerCharge_ = std::max(0.0f, plungerCharge_ - dt * 5.0f);
    }

    // Handle special ball states (Hyperspace Ramp or Wormhole Capture)
    if (ball_.onRamp) {
        updateRampMotion(dt);
    } else if (ball_.inWormhole) {
        ball_.pos = wormholePos();
        ball_.vel = {0.0f, 0.0f};
        ball_.wormholeTimer -= dt;
        wormholeFlash_ = 0.4f;
        if (ball_.wormholeTimer <= 0.0f) {
            ball_.inWormhole = false;
            wormholeCooldown_ = 1.6f;
            float spread = (randFloat() - 0.5f) * 90.0f;
            ball_.vel = {-420.0f + spread, -580.0f};
            ball_.pos = {wormholePos().x - 16.0f, wormholePos().y - 16.0f};
            pushSound(SoundEvent::WormholeEject);
            emitParticles(wormholePos(), 0xFFD500F9, 24, 100.0f, 360.0f);
        }
    } else {
        // High-precision substepped rigid-body physics
        const float subDt = dt / static_cast<float>(PHYSICS_SUBSTEPS);
        for (int s = 0; s < PHYSICS_SUBSTEPS; ++s) {
            stepPhysicsSubstep(subDt);
        }
        checkSpecialMechanisms(dt);
    }

    sanitizeBallState();

    // Update motion trail
    if (ball_.trailCount < Ball::TRAIL_LEN) {
        ball_.trail[ball_.trailCount++] = ball_.pos;
    } else {
        for (int i = 0; i < Ball::TRAIL_LEN - 1; ++i) {
            ball_.trail[i] = ball_.trail[i + 1];
        }
        ball_.trail[Ball::TRAIL_LEN - 1] = ball_.pos;
    }

    // Check ball drain
    if (!ball_.inShooterLane && !ball_.onRamp && !ball_.inWormhole && ball_.pos.y > 888.0f) {
        handleDrain();
    }

    updateParticles(dt);
}

void PinballGame::stepPhysicsSubstep(float subDt) {
    // 1. Update flippers
    updateFlipper(flippers_[0], flippers_[0].pressed, subDt);
    updateFlipper(flippers_[1], flippers_[1].pressed, subDt);

    // 2. Integrate ball gravity & air drag
    ball_.vel.y += GRAVITY * subDt;
    const float damping = 1.0f - 0.055f * subDt;
    ball_.vel.x *= damping;
    ball_.vel.y *= damping;

    // Rest on plunger head inside shooter lane
    if (ball_.inShooterLane && ball_.pos.x > 480.0f) {
        float plungerTopY = 820.0f + plungerCharge_ * 14.0f;
        float restCenterY = plungerTopY - BALL_RADIUS;
        if (ball_.pos.y >= restCenterY && ball_.vel.y >= 0.0f) {
            ball_.pos.y = restCenterY;
            if (ball_.vel.y > 0.0f) {
                ball_.vel.y *= -0.18f;
                if (std::fabs(ball_.vel.y) < 15.0f) ball_.vel.y = 0.0f;
            }
            ball_.vel.x *= 0.85f;
        }
    }

    // Clamp max velocity before position integration
    float spd = length(ball_.vel);
    if (spd > MAX_BALL_SPEED) {
        ball_.vel = ball_.vel * (MAX_BALL_SPEED / spd);
    }

    ball_.pos.x += ball_.vel.x * subDt;
    ball_.pos.y += ball_.vel.y * subDt;

    // Detect exit from shooter lane once ball passes top-left past divider
    if (ball_.inShooterLane && ball_.pos.x < 462.0f && ball_.pos.y < 195.0f) {
        ball_.inShooterLane = false;
    }

    // 3. Collisions: Walls
    for (const auto& w : walls_) {
        collideBallWithWall(w);
    }

    // 4. Collisions: Flippers
    collideBallWithFlipper(flippers_[0]);
    collideBallWithFlipper(flippers_[1]);

    // 5. Collisions: Bumpers
    for (auto& b : bumpers_) {
        collideBallWithBumper(b);
    }

    // 6. Collisions: Drop Targets
    for (auto& t : dropTargets_) {
        if (!t.down) {
            collideBallWithDropTarget(t);
        }
    }

    // 7. Collisions: Active Center Gravity Post (anti-drain bonus defense)
    if (gravityPostTimer_ > 0.0f) {
        Vec2 gp = gravityPostPos();
        float gRad = gravityPostRadius();
        Vec2 delta = ball_.pos - gp;
        float distSq = lengthSq(delta);
        float minDist = BALL_RADIUS + gRad;
        if (distSq < minDist * minDist && distSq > 1e-6f) {
            collideBallWithCircle(gp, gRad, 0.92f, 440.0f);
            pushSound(SoundEvent::GravityPostHit);
            emitParticles(gp, 0xFF00FF88, 12, 80.0f, 260.0f);
            addScore(500, {gp.x, gp.y - 18.0f}, 0xFF00FF88, true);
        }
    }
}

void PinballGame::updateFlipper(Flipper& f, bool pressed, float subDt) {
    f.prevAngle = f.angle;
    float target = pressed ? f.activeAngle : f.restAngle;
    float diff = target - f.angle;
    float maxRate = pressed ? 24.0f : 15.0f; // rad/s
    float maxStep = maxRate * subDt;
    if (std::fabs(diff) <= maxStep) {
        f.angle = target;
    } else {
        f.angle += (diff > 0.0f ? maxStep : -maxStep);
    }
    f.angularVelocity = (f.angle - f.prevAngle) / subDt;
}

void PinballGame::collideBallWithWall(const WallSegment& w) {
    Vec2 ab = w.b - w.a;
    float abLenSq = lengthSq(ab);
    if (abLenSq < 1e-6f) return;

    float t = clampf(dot(ball_.pos - w.a, ab) / abLenSq, 0.0f, 1.0f);
    Vec2 closest = w.a + ab * t;
    Vec2 delta = ball_.pos - closest;
    float distSq = lengthSq(delta);
    if (distSq >= BALL_RADIUS * BALL_RADIUS) return;

    float dist = std::sqrt(distSq);
    Vec2 n = (dist > 1e-5f) ? Vec2{delta.x / dist, delta.y / dist}
                            : normalize({-ab.y, ab.x});

    // One-way gate check: allow passage if moving in allowedNormal direction
    if (w.isOneWay) {
        if (dot(ball_.vel, w.allowedNormal) > 0.0f || dot(n, w.allowedNormal) > 0.25f) {
            return;
        }
    }

    // Push ball out of penetration
    float overlap = BALL_RADIUS - dist;
    ball_.pos.x += n.x * overlap;
    ball_.pos.y += n.y * overlap;

    float vn = dot(ball_.vel, n);
    if (vn < 0.0f) {
        if (w.isSlingshot && !tilted_ && -vn > 90.0f) {
            // Slingshot active kick only on its inward-facing diagonal side
            // Verify normal points generally upward/inward toward center
            bool validSide = (w.slingshotId == 0) ? (n.x > 0.1f && n.y < 0.1f)
                                                  : (n.x < -0.1f && n.y < 0.1f);
            if (validSide) {
                float outSpeed = std::max(-vn * 1.15f, 670.0f);
                ball_.vel.x += n.x * (outSpeed - vn);
                ball_.vel.y += n.y * (outSpeed - vn);
                if (w.slingshotId == 0 || w.slingshotId == 1) {
                    slingshotFlash_[w.slingshotId] = 0.22f;
                }
                pushSound(SoundEvent::SlingshotHit);
                emitParticles(closest, 0xFF00E5FF, 14, 90.0f, 320.0f);
                addScore(750, closest, 0xFF00E5FF, true);
                return;
            }
        }

        // Standard wall bounce
        float rest = w.restitution;
        ball_.vel.x -= (1.0f + rest) * vn * n.x;
        ball_.vel.y -= (1.0f + rest) * vn * n.y;

        if (-vn > 210.0f && wallSoundCooldown_ <= 0.0f) {
            pushSound(SoundEvent::WallHit);
            wallSoundCooldown_ = 0.055f;
        }
    }
}

void PinballGame::collideBallWithFlipper(const Flipper& f) {
    Vec2 dir{std::cos(f.angle), std::sin(f.angle)};
    Vec2 tip = f.pivot + dir * f.length;
    Vec2 ab = tip - f.pivot;
    float abLenSq = lengthSq(ab);
    if (abLenSq < 1e-6f) return;

    float t = clampf(dot(ball_.pos - f.pivot, ab) / abLenSq, 0.0f, 1.0f);
    Vec2 closest = f.pivot + ab * t;
    float capsuleR = f.baseRadius + (f.tipRadius - f.baseRadius) * t;
    float minDist = BALL_RADIUS + capsuleR;

    Vec2 delta = ball_.pos - closest;
    float distSq = lengthSq(delta);
    if (distSq >= minDist * minDist) return;

    float dist = std::sqrt(distSq);
    Vec2 n = (dist > 1e-5f) ? Vec2{delta.x / dist, delta.y / dist}
                            : Vec2{-dir.y, dir.x};

    // Resolve overlap
    float overlap = minDist - dist;
    ball_.pos.x += n.x * overlap;
    ball_.pos.y += n.y * overlap;

    // Velocity of flipper surface at contact point r = closest - pivot
    Vec2 r = closest - f.pivot;
    // 2D cross product omega x r = (-omega * r.y, omega * r.x)
    Vec2 surfVel{-f.angularVelocity * r.y, f.angularVelocity * r.x};
    Vec2 relVel = ball_.vel - surfVel;
    float relVn = dot(relVel, n);

    if (relVn < 0.0f) {
        // Flipper rubber restitution: lower when stationary (for cradling), snappy when swinging up!
        bool swingingUp = f.isRight ? (f.angularVelocity > 1.0f) : (f.angularVelocity < -1.0f);
        float rest = swingingUp ? 0.58f : 0.34f;
        float impulse = -(1.0f + rest) * relVn;
        ball_.vel.x += n.x * impulse;
        ball_.vel.y += n.y * impulse;

        // Add subtle authentic flipper-tip launch transfer when actively swinging upward
        if (swingingUp) {
            float tipFactor = 0.45f + 0.55f * t;
            Vec2 extra = surfVel * (0.28f * tipFactor);
            ball_.vel.x += extra.x;
            ball_.vel.y += extra.y;
            // Ensure minimum crisp upward snap when solidly struck
            if (ball_.vel.y > -450.0f && n.y < -0.35f) {
                ball_.vel.y = std::min(ball_.vel.y, -480.0f - 420.0f * t);
            }
            emitParticles(closest, 0xFFFFD54F, 6, 40.0f, 160.0f);
        }
    }
}

void PinballGame::collideBallWithCircle(Vec2 center, float radius, float restitution, float minKickSpeed) {
    Vec2 delta = ball_.pos - center;
    float distSq = lengthSq(delta);
    float minDist = BALL_RADIUS + radius;
    if (distSq >= minDist * minDist) return;

    float dist = std::sqrt(distSq);
    Vec2 n = (dist > 1e-5f) ? Vec2{delta.x / dist, delta.y / dist}
                            : Vec2{0.0f, -1.0f};

    float overlap = minDist - dist;
    ball_.pos.x += n.x * overlap;
    ball_.pos.y += n.y * overlap;

    float vn = dot(ball_.vel, n);
    if (vn < 0.0f) {
        float outVn = std::max(-vn * restitution, minKickSpeed);
        ball_.vel.x += n.x * (outVn - vn);
        ball_.vel.y += n.y * (outVn - vn);
    }
}

void PinballGame::collideBallWithBumper(Bumper& b) {
    Vec2 delta = ball_.pos - b.pos;
    float distSq = lengthSq(delta);
    float minDist = BALL_RADIUS + b.radius;
    if (distSq >= minDist * minDist) return;

    float kick = tilted_ ? 240.0f : b.kickSpeed;
    collideBallWithCircle(b.pos, b.radius, 0.95f, kick);

    if (!tilted_) {
        b.flashTimer = 0.24f;
        bumperHits_++;
        int newLevel = std::min(4, 1 + bumperHits_ / 10);
        if (newLevel > bumperLevel_) {
            bumperLevel_ = newLevel;
            showBanner("BUMPERS UPGRADED LV." + std::to_string(bumperLevel_) + "!", 2.2f);
            pushSound(SoundEvent::MultiplierUp);
        } else {
            pushSound(SoundEvent::BumperHit);
        }

        static const uint32_t kColors[4] = {0xFF00E5FF, 0xFFFF2E93, 0xFFFFCA28, 0xFF00E676};
        uint32_t col = kColors[b.colorIndex % 4];
        emitParticles(b.pos, col, 16, 110.0f, 340.0f);
        int64_t pts = static_cast<int64_t>(b.basePoints) * static_cast<int64_t>(bumperLevel_);
        addScore(pts, {b.pos.x, b.pos.y - b.radius - 6.0f}, col, true);
    }
}

void PinballGame::collideBallWithDropTarget(DropTarget& t) {
    Vec2 ab = t.b - t.a;
    float abLenSq = lengthSq(ab);
    if (abLenSq < 1e-6f) return;

    float proj = clampf(dot(ball_.pos - t.a, ab) / abLenSq, 0.0f, 1.0f);
    Vec2 closest = t.a + ab * proj;
    Vec2 delta = ball_.pos - closest;
    float distSq = lengthSq(delta);
    constexpr float TARGET_THICKNESS = 4.5f;
    float minDist = BALL_RADIUS + TARGET_THICKNESS;
    if (distSq >= minDist * minDist) return;

    float dist = std::sqrt(distSq);
    Vec2 n = (dist > 1e-5f) ? Vec2{delta.x / dist, delta.y / dist} : t.normal;

    float overlap = minDist - dist;
    ball_.pos.x += n.x * overlap;
    ball_.pos.y += n.y * overlap;

    float vn = dot(ball_.vel, n);
    if (vn < 0.0f) {
        ball_.vel.x -= 1.65f * vn * n.x;
        ball_.vel.y -= 1.65f * vn * n.y;
    }

    if (!tilted_) {
        t.down = true;
        t.flashTimer = 0.35f;
        emitParticles(closest, 0xFFFFAB00, 14, 80.0f, 260.0f);
        addScore(1500, {closest.x + 24.0f, closest.y}, 0xFFFFAB00, true);

        bool allDown = true;
        for (const auto& dtItem : dropTargets_) {
            if (!dtItem.down) {
                allDown = false;
                break;
            }
        }
        if (allDown) {
            pushSound(SoundEvent::TargetBankClear);
            addScore(15000, {130.0f, 475.0f}, 0xFF00FF88, true);
            kickbackArmed_ = true;
            gravityPostTimer_ = 16.0f;
            showBanner("TARGETS CLEARED! SHIELD + KICKBACK ARMED", 2.8f);
            emitParticles({65.0f, 478.0f}, 0xFF00FF88, 28, 120.0f, 380.0f);
            for (auto& dtItem : dropTargets_) {
                dtItem.down = false;
                dtItem.flashTimer = 0.5f;
            }
        } else {
            pushSound(SoundEvent::TargetHit);
        }
    }
}

void PinballGame::checkSpecialMechanisms(float dt) {
    if (ball_.inShooterLane || tilted_) return;

    // 1. Upper Rollover Lanes
    for (auto& r : rollovers_) {
        float dSq = lengthSq(ball_.pos - r.pos);
        bool inside = dSq < (r.radius + BALL_RADIUS * 0.6f) * (r.radius + BALL_RADIUS * 0.6f);
        if (inside && !r.ballInside) {
            r.ballInside = true;
            r.flashTimer = 0.35f;
            bool wasLit = r.lit;
            r.lit = true;
            addScore(wasLit ? 400 : 1200, {r.pos.x, r.pos.y - 14.0f}, 0xFF40C4FF, true);
            emitParticles(r.pos, 0xFF40C4FF, 10, 50.0f, 180.0f);

            bool allLit = rollovers_[0].lit && rollovers_[1].lit && rollovers_[2].lit;
            if (allLit) {
                static const int kMults[] = {1, 2, 3, 4, 5, 8, 10};
                int nextM = multiplier_;
                for (int m : kMults) {
                    if (m > multiplier_) {
                        nextM = m;
                        break;
                    }
                }
                multiplier_ = nextM;
                for (auto& rr : rollovers_) {
                    rr.lit = false;
                    rr.flashTimer = 0.55f;
                }
                addScore(5000, {248.0f, 118.0f}, 0xFFFFEA00, false);
                showBanner("BONUS MULTIPLIER " + std::to_string(multiplier_) + "X!", 2.4f);
                pushSound(SoundEvent::MultiplierUp);
            } else {
                pushSound(SoundEvent::RolloverHit);
            }
        } else if (!inside) {
            r.ballInside = false;
        }
    }

    // 2. Hyperspace Ramp Entrance (shooting fast upward into upper-left channel)
    if (rampCooldown_ <= 0.0f) {
        Vec2 entry = rampEntryPos();
        float dSq = lengthSq(ball_.pos - entry);
        if (dSq < rampEntryRadius() * rampEntryRadius() && ball_.vel.y < -270.0f) {
            ball_.onRamp = true;
            ball_.rampProgress = 0.0f;
            rampGlowTimer_ = 1.6f;
            pushSound(SoundEvent::RampEnter);
            emitParticles(entry, 0xFF00E5FF, 22, 100.0f, 340.0f);
            return;
        }
    }

    // 3. Right Wormhole / Ejector Pocket
    if (wormholeCooldown_ <= 0.0f) {
        Vec2 wh = wormholePos();
        Vec2 toWh = wh - ball_.pos;
        float dist = length(toWh);
        if (dist < 36.0f && dist > 1.0f) {
            // Subtle magnetic gravity well pull near saucer edge
            Vec2 pull = normalize(toWh) * (290.0f * dt);
            ball_.vel.x += pull.x;
            ball_.vel.y += pull.y;
        }
        if (dist < wormholeRadius() && length(ball_.vel) < 920.0f) {
            ball_.inWormhole = true;
            ball_.wormholeTimer = 0.65f;
            ball_.pos = wh;
            ball_.vel = {0.0f, 0.0f};
            wormholeFlash_ = 0.7f;
            pushSound(SoundEvent::WormholeCapture);
            emitParticles(wh, 0xFFD500F9, 20, 60.0f, 240.0f);
            addScore(7500, {wh.x, wh.y - 22.0f}, 0xFFD500F9, true);

            if (!kickbackArmed_) {
                kickbackArmed_ = true;
                showBanner("WORMHOLE! KICKBACK RE-ARMED", 2.4f);
            } else {
                ballSaveTimer_ = std::max(ballSaveTimer_, 10.0f);
                showBanner("WORMHOLE! RE-ENTRY SHIELD ACTIVE", 2.4f);
            }
            return;
        }
    }

    // 4. Left Outlane Kickback Laser (anti-drain mechanism)
    if (kickbackArmed_) {
        Vec2 kb = kickbackPos();
        if (ball_.pos.x > 20.0f && ball_.pos.x < 58.0f &&
            ball_.pos.y > kb.y - 14.0f && ball_.pos.y < kb.y + 20.0f &&
            ball_.vel.y > 0.0f) {
            kickbackArmed_ = false;
            kickbackFlash_ = 0.55f;
            ball_.pos.y = kb.y - 14.0f;
            ball_.vel.x = 18.0f;
            ball_.vel.y = -1120.0f;
            pushSound(SoundEvent::KickbackFire);
            emitParticles(kb, 0xFF00FF88, 26, 120.0f, 420.0f);
            addScore(2500, {kb.x + 36.0f, kb.y - 24.0f}, 0xFF00FF88, true);
            showBanner("KICKBACK SAVE!", 2.0f);
        }
    }

    // 5. Anti-stuck safeguard (only when ball is not intentionally cradled on a held flipper)
    bool nearFlipperCradle = (ball_.pos.y > 720.0f && (flippers_[0].pressed || flippers_[1].pressed));
    if (nearFlipperCradle) {
        ball_.stuckAnchor = ball_.pos;
        ball_.stuckTimer = 0.0f;
    } else {
        if (lengthSq(ball_.pos - ball_.stuckAnchor) > 36.0f) {
            ball_.stuckAnchor = ball_.pos;
            ball_.stuckTimer = 0.0f;
        } else {
            ball_.stuckTimer += dt;
            if (ball_.stuckTimer > 2.8f) {
                ball_.vel.x += (ball_.pos.x < PLAYFIELD_CENTER_X ? 210.0f : -210.0f);
                ball_.vel.y -= 320.0f;
                ball_.stuckTimer = 0.0f;
                ball_.stuckAnchor = ball_.pos;
            }
        }
    }
}

void PinballGame::updateRampMotion(float dt) {
    // Ball glides along elevated glowing hyperspace track over ~1.15 seconds
    ball_.rampProgress += dt * 0.88f;
    rampGlowTimer_ = 0.6f;

    if (ball_.rampProgress >= 1.0f) {
        ball_.onRamp = false;
        ball_.rampProgress = 0.0f;
        rampCooldown_ = 1.4f;
        // Deliver cleanly into Left Inlane right onto the Left Flipper!
        ball_.pos = {77.0f, 640.0f};
        ball_.vel = {0.0f, 175.0f};

        rampShots_++;
        comboCount_++;
        comboTimer_ = 7.0f;
        int64_t rampBonus = 10000LL * static_cast<int64_t>(comboCount_);
        addScore(rampBonus, {165.0f, 220.0f}, 0xFF00E5FF, true);
        pushSound(SoundEvent::RampComplete);
        emitParticles(ball_.pos, 0xFF00E5FF, 22, 70.0f, 240.0f);

        if (comboCount_ >= 2) {
            showBanner("HYPERSPACE COMBO x" + std::to_string(comboCount_) + "!", 2.5f);
        } else {
            showBanner("HYPERSPACE RAMP COMPLETE!", 2.2f);
        }
    } else {
        Vec2 prev = ball_.pos;
        ball_.pos = rampPointAt(ball_.rampProgress);
        ball_.vel = (ball_.pos - prev) * (1.0f / std::max(dt, 1e-4f));
        if (randFloat() < 0.45f) {
            emitParticles(ball_.pos, 0xFF18FFFF, 1, 15.0f, 60.0f);
        }
    }
}

void PinballGame::handleDrain() {
    // Check Center Re-Entry Ball Save Shield!
    if (ballSaveTimer_ > 0.0f && !tilted_) {
        pushSound(SoundEvent::BallSaved);
        showBanner("RE-ENTRY SHIELD! BALL SAVED!", 2.6f);
        emitParticles({PLAYFIELD_CENTER_X, 855.0f}, 0xFF00FF88, 30, 120.0f, 380.0f);
        spawnBallInShooter(true);
        return;
    }

    pushSound(SoundEvent::BallDrain);

    if (ballNumber_ < maxBalls_) {
        ballNumber_++;
        // Reset multiplier on next ball (classic pinball rules)
        multiplier_ = 1;
        comboCount_ = 0;
        comboTimer_ = 0.0f;
        spawnBallInShooter(false);
        showBanner("BALL " + std::to_string(ballNumber_) + " - READY TO LAUNCH", 2.6f);
    } else {
        mode_ = GameMode::GameOver;
        ball_.active = false;
        if (score_ > highScore_) {
            highScore_ = score_;
        }
        pushSound(SoundEvent::GameOver);
        showBanner("GAME OVER - PRESS ENTER / F2", 9999.0f);
    }
}

void PinballGame::sanitizeBallState() {
    if (!isFiniteVec(ball_.pos) || !isFiniteVec(ball_.vel)) {
        spawnBallInShooter(false);
        return;
    }
    // Hard containment box so ball can never escape logical bounds
    if (ball_.pos.x < 10.0f || ball_.pos.x > PLAYFIELD_W - 10.0f ||
        ball_.pos.y < 10.0f || ball_.pos.y > PLAYFIELD_H + 50.0f) {
        if (ball_.pos.y > 888.0f && !ball_.inShooterLane) {
            ball_.pos.y = 892.0f;
        } else {
            ball_.pos.x = clampf(ball_.pos.x, 34.0f, 506.0f);
            ball_.pos.y = clampf(ball_.pos.y, 40.0f, 830.0f);
            ball_.vel = {0.0f, 0.0f};
        }
    }
    float spd = length(ball_.vel);
    if (spd > MAX_BALL_SPEED) {
        ball_.vel = ball_.vel * (MAX_BALL_SPEED / spd);
    }
}

void PinballGame::updateParticles(float dt) {
    for (auto it = particles_.begin(); it != particles_.end();) {
        it->life -= dt;
        if (it->life <= 0.0f) {
            it = particles_.erase(it);
        } else {
            it->pos.x += it->vel.x * dt;
            it->pos.y += it->vel.y * dt;
            it->vel.x *= (1.0f - 2.2f * dt);
            it->vel.y *= (1.0f - 2.2f * dt);
            ++it;
        }
    }
    for (auto it = floatingScores_.begin(); it != floatingScores_.end();) {
        it->life -= dt;
        if (it->life <= 0.0f) {
            it = floatingScores_.erase(it);
        } else {
            it->pos.y -= 42.0f * dt;
            ++it;
        }
    }
}

} // namespace pinball
