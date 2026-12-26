#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace pinball {

// Logical playfield dimensions (pixels in logical coordinate space)
constexpr float PLAYFIELD_W = 540.0f;
constexpr float PLAYFIELD_H = 900.0f;
constexpr float HUD_W = 300.0f;
constexpr float CANVAS_W = PLAYFIELD_W + HUD_W; // 840
constexpr float CANVAS_H = PLAYFIELD_H;          // 900

constexpr float BALL_RADIUS = 11.5f;
constexpr float GRAVITY = 1040.0f;
constexpr float MAX_BALL_SPEED = 1950.0f;
constexpr float FIXED_DT = 1.0f / 60.0f;
constexpr int PHYSICS_SUBSTEPS = 12;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

enum class SoundEvent : uint8_t {
    FlipperUp,
    FlipperDown,
    BumperHit,
    SlingshotHit,
    WallHit,
    TargetHit,
    TargetBankClear,
    RolloverHit,
    MultiplierUp,
    PlungerLaunch,
    RampEnter,
    RampComplete,
    WormholeCapture,
    WormholeEject,
    KickbackFire,
    BallSaved,
    GravityPostHit,
    Nudge,
    TiltWarning,
    TiltLocked,
    BallDrain,
    GameOver,
    NewGame
};

enum class GameMode : uint8_t {
    Attract,   // Title / ready screen waiting for start
    Playing,
    Paused,
    GameOver
};

struct WallSegment {
    Vec2 a;
    Vec2 b;
    float restitution = 0.55f;
    bool isSlingshot = false;
    int slingshotId = -1;     // 0 = left, 1 = right
    bool isOneWay = false;    // Allows passage along allowedNormal direction
    Vec2 allowedNormal{0.0f, 0.0f};
    bool visible = true;
};

struct Bumper {
    Vec2 pos;
    float radius = 24.0f;
    float kickSpeed = 680.0f;
    int basePoints = 500;
    float flashTimer = 0.0f;
    int colorIndex = 0; // 0=cyan, 1=magenta, 2=gold, 3=emerald
};

struct Flipper {
    Vec2 pivot;
    float length = 76.0f;
    float baseRadius = 11.0f;
    float tipRadius = 7.0f;
    float restAngle = 0.0f;
    float activeAngle = 0.0f;
    float angle = 0.0f;
    float prevAngle = 0.0f;
    float angularVelocity = 0.0f;
    bool isRight = false;
    bool pressed = false;
};

struct DropTarget {
    Vec2 a;
    Vec2 b;
    Vec2 normal;
    bool down = false;
    float flashTimer = 0.0f;
};

struct RolloverLane {
    Vec2 pos;
    float radius = 15.0f;
    bool lit = false;
    bool ballInside = false;
    float flashTimer = 0.0f;
};

struct Particle {
    Vec2 pos;
    Vec2 vel;
    float life = 0.0f;
    float maxLife = 0.4f;
    float size = 3.0f;
    uint32_t color = 0xFF00FFFF; // ARGB
};

struct FloatingScore {
    Vec2 pos;
    std::string text;
    float life = 0.0f;
    float maxLife = 0.9f;
    uint32_t color = 0xFFFFFF00;
};

struct Ball {
    Vec2 pos{501.0f, 795.0f};
    Vec2 vel{0.0f, 0.0f};
    bool inShooterLane = true;
    bool active = true;

    // Elevated hyperspace ramp state
    bool onRamp = false;
    float rampProgress = 0.0f; // 0..1

    // Wormhole capture state
    bool inWormhole = false;
    float wormholeTimer = 0.0f;

    // Anti-stuck tracker
    Vec2 stuckAnchor{501.0f, 795.0f};
    float stuckTimer = 0.0f;

    // Trail history for visual motion streak
    static constexpr int TRAIL_LEN = 12;
    std::array<Vec2, TRAIL_LEN> trail{};
    int trailCount = 0;
};

struct InputState {
    bool leftFlipper = false;
    bool rightFlipper = false;
    bool plungerHold = false;
    bool nudgeLeft = false;
    bool nudgeRight = false;
    bool nudgeUp = false;
    // Optional direct analog plunger pull from mouse drag [0..1], <0 means unused
    float mousePlungerCharge = -1.0f;
};

class PinballGame {
public:
    PinballGame();

    void resetGame();
    void startNewGame();
    void togglePause();

    // Advance simulation by dt seconds (clamped and sanitized safely)
    void update(float dt, const InputState& input);

    // Trigger one-shot nudge directly (edge-triggered by UI)
    void triggerNudge(float dirX, float dirY);

    // High score persistence helpers (pure string/int parsing, testable without OS)
    void setHighScore(int64_t score);
    static int64_t parseHighScoreText(const std::string& raw);
    static std::string serializeHighScore(int64_t score);

    // Consume queued sound events since last frame
    std::vector<SoundEvent> consumeSounds();

    // Public read-only accessors for renderer & tests
    GameMode mode() const { return mode_; }
    const Ball& ball() const { return ball_; }
    const std::vector<WallSegment>& walls() const { return walls_; }
    const std::vector<Bumper>& bumpers() const { return bumpers_; }
    const std::array<Flipper, 2>& flippers() const { return flippers_; }
    const std::array<DropTarget, 3>& dropTargets() const { return dropTargets_; }
    const std::array<RolloverLane, 3>& rollovers() const { return rollovers_; }
    const std::vector<Particle>& particles() const { return particles_; }
    const std::vector<FloatingScore>& floatingScores() const { return floatingScores_; }

    int64_t score() const { return score_; }
    int64_t highScore() const { return highScore_; }
    int ballNumber() const { return ballNumber_; }
    int maxBalls() const { return maxBalls_; }
    int multiplier() const { return multiplier_; }
    int bumperLevel() const { return bumperLevel_; }
    int bumperHits() const { return bumperHits_; }
    int rampShots() const { return rampShots_; }
    int comboCount() const { return comboCount_; }
    float comboTimer() const { return comboTimer_; }
    int rankIndex() const;
    const char* rankTitle() const;

    float plungerCharge() const { return plungerCharge_; }
    bool kickbackArmed() const { return kickbackArmed_; }
    float kickbackFlash() const { return kickbackFlash_; }
    float ballSaveTimer() const { return ballSaveTimer_; }
    float gravityPostTimer() const { return gravityPostTimer_; }
    float slingshotFlash(int id) const { return (id == 0 || id == 1) ? slingshotFlash_[id] : 0.0f; }
    float wormholeFlash() const { return wormholeFlash_; }
    float rampGlowTimer() const { return rampGlowTimer_; }
    float shakeOffsetX() const { return shakeX_; }
    float shakeOffsetY() const { return shakeY_; }
    bool isTilted() const { return tilted_; }
    int tiltWarnings() const { return tiltWarnings_; }
    float elapsedTime() const { return elapsedTime_; }

    const std::string& bannerText() const { return bannerText_; }
    float bannerTimer() const { return bannerTimer_; }

    // Geometry constants exposed for renderer
    static Vec2 wormholePos() { return {415.0f, 418.0f}; }
    static float wormholeRadius() { return 18.0f; }
    static Vec2 gravityPostPos() { return {251.0f, 834.0f}; }
    static float gravityPostRadius() { return 8.5f; }
    static Vec2 rampEntryPos() { return {72.0f, 345.0f}; }
    static float rampEntryRadius() { return 24.0f; }
    static Vec2 kickbackPos() { return {40.0f, 722.0f}; }
    static Vec2 rampPointAt(float t);

    // Deterministic RNG seed override for reproducible tests
    void setRngSeed(uint32_t seed) { rngState_ = seed ? seed : 1u; }

private:
    void buildTableGeometry();
    void spawnBallInShooter(bool isBallSaveRelauch);
    void stepFixed(float dt, const InputState& input);
    void stepPhysicsSubstep(float subDt);
    void updateFlipper(Flipper& f, bool pressed, float subDt);
    void collideBallWithWall(const WallSegment& w);
    void collideBallWithFlipper(const Flipper& f);
    void collideBallWithBumper(Bumper& b);
    void collideBallWithDropTarget(DropTarget& t);
    void collideBallWithCircle(Vec2 center, float radius, float restitution, float minKickSpeed);
    void checkSpecialMechanisms(float dt);
    void updateRampMotion(float dt);
    void updateParticles(float dt);
    void addScore(int64_t basePoints, Vec2 popupPos, uint32_t color, bool applyMultiplier = true);
    void emitParticles(Vec2 pos, uint32_t color, int count, float speedMin, float speedMax);
    void showBanner(const std::string& text, float duration = 2.4f);
    void pushSound(SoundEvent ev);
    void rotateRollovers(bool right);
    void handleDrain();
    void sanitizeBallState();
    float randFloat(); // [0, 1)

    GameMode mode_ = GameMode::Attract;
    Ball ball_;
    std::vector<WallSegment> walls_;
    std::vector<Bumper> bumpers_;
    std::array<Flipper, 2> flippers_;
    std::array<DropTarget, 3> dropTargets_;
    std::array<RolloverLane, 3> rollovers_;
    std::vector<Particle> particles_;
    std::vector<FloatingScore> floatingScores_;
    std::vector<SoundEvent> soundQueue_;

    int64_t score_ = 0;
    int64_t highScore_ = 50000;
    int ballNumber_ = 1;
    int maxBalls_ = 3;
    int multiplier_ = 1;
    int bumperHits_ = 0;
    int bumperLevel_ = 1;
    int rampShots_ = 0;
    int comboCount_ = 0;
    float comboTimer_ = 0.0f;

    float plungerCharge_ = 0.0f;
    bool prevPlungerHold_ = false;
    bool prevLeftFlipper_ = false;
    bool prevRightFlipper_ = false;
    bool prevNudgeLeft_ = false;
    bool prevNudgeRight_ = false;
    bool prevNudgeUp_ = false;

    bool kickbackArmed_ = true;
    float kickbackFlash_ = 0.0f;
    float ballSaveTimer_ = 0.0f;
    float gravityPostTimer_ = 0.0f;
    float slingshotFlash_[2] = {0.0f, 0.0f};
    float wormholeFlash_ = 0.0f;
    float wormholeCooldown_ = 0.0f;
    float rampGlowTimer_ = 0.0f;
    float rampCooldown_ = 0.0f;
    float wallSoundCooldown_ = 0.0f;

    // Nudge & Tilt
    float tiltHeat_ = 0.0f;
    int tiltWarnings_ = 0;
    bool tilted_ = false;
    float nudgeCooldown_ = 0.0f;
    float shakeTimer_ = 0.0f;
    float shakeAmp_ = 0.0f;
    float shakeX_ = 0.0f;
    float shakeY_ = 0.0f;

    float accumulator_ = 0.0f;
    float elapsedTime_ = 0.0f;
    std::string bannerText_ = "PRESS SPACE OR ENTER TO LAUNCH";
    float bannerTimer_ = 0.0f;

    uint32_t rngState_ = 0x5A17CAFEu;
};

} // namespace pinball
